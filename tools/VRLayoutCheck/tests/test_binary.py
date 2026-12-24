"""What an exe's calls say of a class's size."""

import unittest

from tools.VRLayoutCheck.binary import allocated_sizes


class Allocations(unittest.TestCase):
    def test_the_size_is_where_the_allocator_takes_it(self):
        heap, left_over = ("v", 0, 0x392E500), ("i", 0, 0x9C0)
        self.assertEqual(allocated_sizes([{"rcx": heap, "rdx": ("i", 0, 0x58)}, {"rcx": heap, "rdx": ("i", 0, 0x20)}, {"rcx": left_over}]), [0x58, 0x20, None])
        self.assertEqual(allocated_sizes([{"rcx": ("i", 0, 0x58), "rdx": left_over}, {"rcx": ("i", 0, 0x20)}, {"rdx": left_over}]), [0x58, 0x20, None])


if __name__ == "__main__":
    unittest.main()
