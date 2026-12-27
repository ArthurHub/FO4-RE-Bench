"""How a class declaration is measured: MSVC's rules, and where the size of a member's type isn't known."""

import unittest

from tools.DecompIndex import layouts


def read(text: str) -> dict[str, tuple[int, dict[str, int | None]]]:
    """
    Each class of a text: its size, and its members' offsets by name.
    """
    return {copy.name: (copy.size, {member.name: member.offset for member in copy.members}) for copy in layouts.read(text, lambda name: None)}


class Layouts(unittest.TestCase):
    def test_the_vtable_pointer_comes_before_a_base_without_one(self):
        found = read("""
            struct Count { volatile long refs; };
            class Face : public Count { public: virtual ~Face(); };
            class Impl : public Face { virtual ~Impl(); void* name; int z; };
        """)
        self.assertEqual(found["Face"][0], 0x10)
        self.assertEqual(found["Impl"], (0x20, {"name": 0x10, "z": 0x18}))

    def test_an_alignment_moves_a_member_and_rounds_the_size(self):
        found = read("""
            class __declspec(align(16)) Wide : public Three { };
            class Three { float x, y, z; };
            struct Holder { int first; Wide wide; char last; };
        """)
        self.assertEqual(found["Wide"][0], 0x10)
        self.assertEqual(found["Holder"], (0x30, {"first": 0, "wide": 0x10, "last": 0x20}))

    def test_bit_fields_share_a_unit_of_one_size(self):
        found = read("struct Bits { int first; bool a : 1; bool b : 1; unsigned c : 30; unsigned d : 31; unsigned e : 2; };")
        self.assertEqual(found["Bits"][1], {"first": 0, "a": 4, "b": 4, "c": 8, "d": 12, "e": 16})

    def test_an_unnamed_union_has_the_size_of_its_largest_member(self):
        found = read("struct Value { char pad00[0x10]; union { int a; void* b; }; int c; };")
        self.assertEqual(found["Value"][1]["c"], 0x18)

    def test_a_member_of_an_unknown_size_hides_the_offsets_behind_it(self):
        found = read("""
            struct Partly { bool on; Foreign f; int lost;
                int known;  // +0x20
                int next; };
        """)
        self.assertEqual(found["Partly"][1], {"on": 0, "f": None, "lost": None, "known": 0x20, "next": 0x24})

    def test_an_offset_the_source_states_is_marked(self):
        (copy,) = layouts.read("struct S { int a;  // +0x0\n int b; };", lambda name: None)
        self.assertEqual([member.said for member in copy.members], [True, False])

    def test_static_members_functions_and_types_take_no_room(self):
        found = read("struct S { static int count; struct Ahead; void Run(int a); typedef int Number; void (*call)(int); int last; };")
        self.assertEqual(found["S"][1], {"call": 0, "last": 8})


if __name__ == "__main__":
    unittest.main()
