"""Where the slots of made-up vtables went, by the functions that are paired."""

import unittest

from tools.VRLayoutCheck.check import where_slots_went

LENGTHS = {0: (6, 6)}


class Slots(unittest.TestCase):
    def went(self, *paired: dict[int, int], lengths: dict[int, tuple[int, int]] = LENGTHS) -> dict[int, int]:
        return where_slots_went([({0: slots}, 0) for slots in paired], lengths)[0]

    def test_a_vtable_without_a_pair_has_no_say(self):
        # vtables that show nothing, or only that the destructor is first, against one whose functions moved
        self.assertEqual(self.went(*[{}] * 5, *[{0: 0}] * 5, {0: 0, 2: 4, 4: 6}, lengths={0: (6, 8)}), {0: 0, 2: 4, 3: 5, 4: 6, 5: 7})

    def test_what_stands_between_two_pairs_moves_along(self):
        self.assertEqual(self.went({1: 1}, {3: 3}), {slot: slot for slot in range(6)})

    def test_as_many_functions_do_not_hide_a_move(self):
        # the vtables are as long, but two were added in front and two are gone behind
        self.assertEqual(self.went({0: 0}, {2: 4}), {0: 0, 2: 4})

    def test_most_functions_win(self):
        self.assertEqual(self.went({1: 1}, {1: 2}, {1: 2})[1], 2)

    def test_the_slots_keep_their_order(self):
        self.assertEqual(self.went({2: 4}, {2: 4}, {3: 1}, lengths={0: (4, 9)}), {2: 4})

    def test_nothing_is_paired(self):
        self.assertEqual(self.went({}), {slot: slot for slot in range(6)})
        self.assertEqual(self.went({}, lengths={0: (6, 7)}), {})

    def test_a_base_further_in_the_object(self):
        self.assertEqual(where_slots_went([({16: {1: 2}}, 16)], {0: (2, 3)})[0][1], 2)


if __name__ == "__main__":
    unittest.main()
