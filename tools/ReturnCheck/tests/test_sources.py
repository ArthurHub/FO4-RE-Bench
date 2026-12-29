"""Where a result comes from, over made-up code."""

import unittest

from tools.ReturnCheck.tests.support import results


def kinds(ways):
    """
    The kinds of origin per way out.
    """
    return [{source.kind for source in some} for some in ways]


class Origins(unittest.TestCase):
    def test_a_flag_and_a_constant(self):
        ways = results({0x1000: "cmp ecx, 5\nsete al\nret"})
        self.assertEqual([{"flag"}], kinds(ways))
        self.assertEqual({1}, {source.width for source in ways[0]})
        self.assertEqual([{"const"}], kinds(results({0x1000: "xor eax, eax\nret"})))

    def test_both_ways_of_a_branch(self):
        ways = results({0x1000: "test rcx, rcx\nje 0x1014\nmov rax, qword ptr [rcx + 8]\nret\nnop\nxor eax, eax\nret"})
        self.assertEqual([{"const"}, {"load"}], sorted(kinds(ways), key=str))

    def test_a_register_that_kept_the_result(self):
        ways = results({0x1000: "mov ebx, dword ptr [rcx]\ncall 0x2000\nmov eax, ebx\nret", 0x2000: "ret"}, silent=(0x2000,))
        self.assertEqual([("load", 4)], [(source.kind, source.width) for source in ways[0]])

    def test_a_called_function_s_result(self):
        ways = results({0x1000: "call 0x2000\nret", 0x2000: "cmp ecx, 5\nsetne al\nret"})
        self.assertEqual([{"flag"}], kinds(ways))

    def test_a_jump_to_another_function(self):
        self.assertEqual([{"flag"}], kinds(results({0x1000: "jmp 0x2000", 0x2000: "sete al\nret"})))

    def test_a_call_that_gives_nothing(self):
        self.assertEqual([{"stale"}], kinds(results({0x1000: "call 0x2000\nret", 0x2000: "ret"}, silent=(0x2000,))))

    def test_nothing_is_set(self):
        self.assertEqual([{"none"}], kinds(results({0x1000: "mov dword ptr [rcx], 1\nret"})))

    def test_a_released_lock_leaves_no_result(self):
        # the count of a global lock, and of one behind a pointer
        for counter in ("dword ptr [rip + 0x9000]", "dword ptr [rdi + 4]"):
            with self.subTest(counter):
                ways = results({0x1000: f"mov eax, {counter}\nlea ecx, [rax - 1]\ntest ecx, ecx\njne 0x1018\nlock cmpxchg {counter}, edx\nret\nlock dec {counter}\nret"})
                self.assertEqual([{"stale"}, {"stale"}], kinds(ways))

    def test_a_count_that_is_no_lock(self):
        self.assertEqual([{"load"}], kinds(results({0x1000: "mov eax, dword ptr [rdi + 4]\nret"})))

    def test_a_small_write_leaves_the_upper_half(self):
        (source,) = results({0x1000: "mov al, byte ptr [rcx]\nret"})[0]
        self.assertEqual((1, 1), (source.width, source.written))


if __name__ == "__main__":
    unittest.main()
