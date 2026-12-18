"""The comparisons, on small libraries."""

import unittest

from tools.LibxseSync import compare
from tools.LibxseSync.tests.support import side

IDS = """
namespace RE::ID
{
    namespace A
    {
        inline constexpr REL::ID Play{ 2267101 };
        inline constexpr REL::ID Stop1{ 2267102 };
        inline constexpr REL::ID Stop2{ 2267103 };
        inline constexpr REL::ID Wrapped{ REL::ID(2224540) };
        inline constexpr REL::ID ctor2{};
        inline constexpr REL::ID Gone{ 0 };  // 33658 - inlined?
    }

    namespace B::C
    {
        inline constexpr REL::ID Play{ 4796375 };
    }
}
"""


def method(name: str, relocation: str, params: str = "") -> str:
    """
    An inline engine call, as both libraries write it.
    """
    return f"void {name}({params}) {{ using func_t = decltype(&A::{name}); static REL::Relocation<func_t> func{{ {relocation} }}; func(this); }}\n"


def libxse(body: str = "", **files: str) -> compare.Side:
    """
    A libxse with the IDs above and a class A.
    """
    return side(include__RE__IDs=IDS, include__RE__A="class A {" + body + "};", **files)


class CompareTests(unittest.TestCase):
    def test_every_id_entry_form_is_read(self):
        entries = compare.read_ids(libxse().tree)
        self.assertEqual(
            [(entry.name, entry.id) for entry in entries],
            [("A::Play", 2267101), ("A::Stop1", 2267102), ("A::Stop2", 2267103), ("A::Wrapped", 2224540), ("A::ctor2", 0), ("A::Gone", 0), ("B::C::Play", 4796375)],
        )
        self.assertEqual(entries[5].comment, "33658 - inlined?")

    def test_a_type_is_matched_by_its_qualified_name(self):
        theirs = side(a="struct K { struct Event { int a; }; }; struct Both { enum Flag { kA }; }; struct Out { int b; };")
        ours = side(a="struct Both { struct Event { int a; }; enum Flag { kA }; struct Out { int b; }; };")
        same, moved, missing = compare.match_types(theirs, ours)
        self.assertEqual(set(same), {"Both", "Both::Flag"})
        self.assertEqual(moved["Out"], "Both::Out")
        self.assertIn("K", missing)

    def test_an_overload_is_not_an_id_conflict_and_another_id_is(self):
        theirs = libxse(method("Play", "ID::A::Play") + method("Stop", "ID::A::Stop1") + method("Stop", "ID::A::Stop2", "int a_x"))
        ours = side(CommonLibF4__A="class A {" + method("Play", "REL::RelocationID(55, 2267999)") + method("Stop", "REL::RelocationID(66, 2267102)") + "};")
        entries = compare.read_ids(theirs.tree)
        conflicts = compare.id_conflicts(entries, compare.id_users(theirs, entries), compare.relocations(ours), compare.numbers(ours.tree))
        self.assertEqual([entry.name for entry, _ in conflicts], ["A::Play"])

    def test_relocation_numbers_by_runtime(self):
        ours = side(a="class A {\n" + method("P", "REL::VariantID(11, 22, 0xC34EC0, 44)") + method("Q", "REL::RelocationID(1, 2)").replace("};", "};  // VR: tested") + "};")
        variant, pair = compare.relocations(ours)
        self.assertEqual((variant.ids(), variant.flat_id()), ({11, 22, 44}, 44))
        self.assertEqual((pair.ids(), pair.flat_id(), pair.marker, pair.function.name), ({1, 2}, 2, "tested", "Q"))

    def test_a_handle_by_value_is_a_signature_difference(self):
        theirs = libxse(method("Play", "ID::A::Play", "const Handle& a_h, std::span<T*> a_s"))
        for param, different in (("Handle a_h, std::span<T*> a_s", 1), ("Handle& a_other, std::span<T*> a_s = {}", 0), ("Handle& a_h", 1)):
            ours = side(a="class A {" + method("Play", "REL::RelocationID(55, 2267101)", param) + "};")
            compared, found = compare.signature_differences(theirs, ours, compare.read_ids(theirs.tree), compare.relocations(ours))
            self.assertEqual((compared, len(found)), (1, different), param)

    def test_layouts_slots_and_unnamed_fields(self):
        theirs = side(a="class A { virtual void F(); // 02\n int x; // 10\n int named; // 18\n }; class hkA { virtual void G(); // 10\n };")
        ours = side(a="class A { virtual void F(); // 03\n int x; // 14\n int unk18; // 18\n }; class hkA { virtual void G(); // 02\n };")
        offsets, slots, unnamed = compare.layout_differences(theirs, ours, {"A": "A", "hkA": "hkA"})
        self.assertEqual(offsets, [("A", [("x", 0x10, 0x14)])])
        self.assertEqual(slots, [("A", [("F", [2], [3])])])
        self.assertEqual([(name, field, theirs_name) for name, field, _, theirs_name, _ in unnamed], [("A", "unk18", "named")])

    def test_enums_compare_by_bits(self):
        theirs = side(a="enum class E : std::uint32_t { kNone = 0xFFFFFFFF, kA = 1, kB = 14, kNew = 5 };")
        ours = side(a="enum class E { kNone = -1, kA = 1, kB = 30 };")
        _, found = compare.enum_differences(theirs, ours, {"E": "E"})
        self.assertEqual(found, [{"name": "E", "cl_name": "E", "libxse_only": {"kNew": 5}, "cl_only": {}, "values": {"kB": (14, 30)}}])


if __name__ == "__main__":
    unittest.main()
