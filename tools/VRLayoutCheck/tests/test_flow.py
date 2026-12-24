"""How an argument is followed through a function. Each test steps through a few instructions."""

import unittest

from tools.VRLayoutCheck.flow import Flow, Tracker
from tools.VRLayoutCheck.flow import follow as follow_pieces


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


class Pieces(unittest.TestCase):
    class Code:
        """
        An image of nothing but the given bytes, from 0x1000 on.
        """

        def __init__(self, data: str):
            self.data = bytes.fromhex(data)

        def file_offset(self, rva: int) -> int:
            return rva - 0x1000

    def test_the_code_runs_into_the_piece_behind_it(self):
        # mov rsi, rcx | movzx ebp, dl; ret | mov eax, r8d; ret: the second piece has unwind data of its own
        image = self.Code("488BF1" "0FB6EA" "C3" "418BC0" "C3")
        self.assertEqual(follow_pieces(image, [(0x1000, 0x1003), (0x1003, 0x1007), (0x1007, 0x100B)]).uses, {"rcx": 8, "rdx": 1})
        self.assertEqual(follow_pieces(image, [(0x1000, 0x1003), (0x1007, 0x100B)]).uses, {"rcx": 8})

    def test_a_piece_elsewhere_is_reached_by_a_jump(self):
        # je 0x1006 | mov eax, r8d; ret | movzx ebp, dl; ret
        image = self.Code("7404" "418BC0" "C3" "0FB6EA" "C3")
        self.assertEqual(follow_pieces(image, [(0x1000, 0x1002), (0x1006, 0x100A)]).uses, {"rdx": 1})

    def test_a_return_with_a_prefix(self):
        # repz ret | mov eax, edx; ret
        self.assertEqual(follow_pieces(self.Code("F3C3" "8BC2" "C3"), [(0x1000, 0x1005)]).uses, {})


class Signatures(unittest.TestCase):
    def test_arguments_read(self):
        found = follow("sub rsp, 0x28", "mov eax, dword ptr [rsp + 0x50]", "movzx edx, dl", "xor r8d, r8d", "mov r9, r8", "comiss xmm3, dword ptr [rcx]", "ret ")
        self.assertEqual(found.uses, {"rdx": 1, "rcx": 8, "xmm3": 4})
        self.assertEqual(found.stack, [0x28])

    def test_a_product_of_two_registers_overwrites_rdx(self):
        self.assertEqual(follow("imul r10", "sar rdx, 4", "ret ").uses, {})
        self.assertEqual(follow("imul rdx, r10", "ret ").uses, {"rdx": 8})

    def test_a_register_written_whole_is_not_read(self):
        for line in ("or r8d, 0xffffffff", "or r8, 0xffffffffffffffff", "movabs r8, 0x123456789a", "movmskps r8d, xmm5", "imul r8d, dword ptr [rcx], 0x30", "nop dword ptr [r8 + r8]"):
            self.assertNotIn("r8", follow(line, "mov eax, r8d" if "nop" not in line else "ret ", "ret ").uses, line)
        for line in ("cvtdq2ps xmm1, xmm5", "sqrtss xmm1, xmm5", "rcpps xmm1, xmm5", "xorpd xmm1, xmm1", "pcmpeqd xmm1, xmm1"):
            self.assertNotIn("xmm1", follow(line, "addss xmm5, xmm1", "ret ").uses, line)

    def test_a_register_written_in_part_is_read(self):
        self.assertEqual(follow("or r8d, 0xff", "ret ").uses, {"r8": 4})
        self.assertEqual(follow("or r8d, r9d", "ret ").uses, {"r8": 4, "r9": 4})
        self.assertEqual(follow("addss xmm1, xmm5", "ret ").uses, {"xmm1": 4})

    def test_results(self):
        self.assertEqual(follow("mov al, byte ptr [rcx]", "ret ").returns, "al")
        self.assertEqual(follow("movss xmm0, dword ptr [rcx]", "ret ").returns, "xmm0")
        self.assertEqual(follow("mov rax, rdx", "ret ").returns, "argument 1")

    def test_every_return_counts(self):
        found = follow("test ecx, ecx", "je 0x1010", "mov al, 1", "ret ", "ret ")
        self.assertEqual(found.results, {("rax", "al"), ("rax", "none"), ("xmm0", "none")})

    def test_the_argument_a_result_points_at(self):
        self.assertEqual(follow("mov rbx, rdx", "call 0x5000", "mov rax, rbx", "ret ").gives, {1})
        self.assertEqual(follow("lea rax, [rdx + 8]", "ret ").gives, set())

    def test_the_call_a_result_is_from(self):
        self.assertEqual(follow("call 0x5000", "add rsp, 0x28", "ret ").passes, {0})
        self.assertEqual(follow("call 0x5000", "xor eax, eax", "ret ").passes, set())
        self.assertEqual(follow("mov rcx, rdx", "jmp 0x5000").passes, {1})


if __name__ == "__main__":
    unittest.main()
