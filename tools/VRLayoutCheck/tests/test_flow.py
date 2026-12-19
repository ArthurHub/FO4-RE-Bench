"""How an argument is followed through a function. Each test steps through a few instructions."""

import unittest

from tools.VRLayoutCheck.flow import Flow, Tracker


def follow(*lines: str) -> Flow:
    """
    Steps through instructions written as `mnemonic operands`, each four bytes long from 0x1000 on.
    """
    tracker = Tracker(0x1000)
    tracker.pieces = [(0x1000, 0x1000 + len(lines) * 4)]
    live = True
    for i, line in enumerate(lines):
        address = 0x1000 + i * 4
        mnemonic, _, operands = line.partition(" ")
        live = tracker.join(address, live)
        if live and tracker.step(i, address, 4, mnemonic, operands) == "end":
            live = False
    return tracker.flow


class Following(unittest.TestCase):
    def test_through_registers_and_offsets(self):
        found = follow("mov rbx, rcx", "lea rdi, [rbx + 0x20]", "mov dword ptr [rdi + 8], eax", "movss xmm0, dword ptr [rbx + 0x14]")
        self.assertEqual(found.accesses, [(0, 0x28, 4, "w", 2), (0, 0x14, 4, "r", 3)])

    def test_through_the_stack(self):
        found = follow("push rbx", "sub rsp, 0x20", "mov qword ptr [rsp + 0x38], rdx", "call 0x5000", "mov rax, qword ptr [rsp + 0x38]", "mov cl, byte ptr [rax + 5]")
        self.assertEqual(found.accesses, [(1, 5, 1, "r", 5)])

    def test_a_call_forgets_the_volatile_registers(self):
        found = follow("mov rbx, rcx", "call 0x5000", "mov eax, dword ptr [rcx + 8]", "mov eax, dword ptr [rbx + 8]")
        self.assertEqual(found.accesses, [(0, 8, 4, "r", 3)])
        self.assertEqual(found.calls[0][:2], (0x5000, 1))
        self.assertEqual(found.calls[0][2]["rcx"], ("p", 0, 0))

    def test_after_a_jump_only_what_both_ways_agree_on(self):
        found = follow("mov rbx, rcx", "je 0x100c", "mov rbx, rdx", "mov eax, dword ptr [rbx + 8]", "mov eax, dword ptr [rcx + 4]")
        self.assertEqual(found.accesses, [(0, 4, 4, "r", 4)])

    def test_code_behind_a_return_continues_from_its_jump(self):
        found = follow("mov rbx, rcx", "je 0x1010", "mov rbx, rdx", "ret ", "mov eax, dword ptr [rbx + 8]")
        self.assertEqual(found.accesses, [(0, 8, 4, "r", 4)])

    def test_a_vtable_in_what_an_allocation_returned(self):
        found = follow("mov edx, 0x90", "call 0x5000", "lea rcx, [rip + 0x100]", "mov qword ptr [rax], rcx")
        self.assertEqual(found.calls[0][2]["rdx"], ("i", 0, 0x90))
        self.assertEqual(found.tables, [(("r", 1, 0), 0x110C, 3)])


class Signatures(unittest.TestCase):
    def test_arguments_read(self):
        found = follow("sub rsp, 0x28", "mov eax, dword ptr [rsp + 0x50]", "movzx edx, dl", "xor r8d, r8d", "mov r9, r8", "comiss xmm3, dword ptr [rcx]", "ret ")
        self.assertEqual(found.uses, {"rdx": 1, "rcx": 8, "xmm3": 4})
        self.assertEqual(found.stack, [0x28])

    def test_results(self):
        self.assertEqual(follow("mov al, byte ptr [rcx]", "ret ").returns, "al")
        self.assertEqual(follow("movss xmm0, dword ptr [rcx]", "ret ").returns, "xmm0")
        self.assertEqual(follow("mov rax, rdx", "ret ").returns, "argument 1")


if __name__ == "__main__":
    unittest.main()
