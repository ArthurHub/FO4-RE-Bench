"""The scope scanner on the header forms both libraries use."""

import unittest

from tools.LibxseSync import cpp
from tools.LibxseSync.tests.support import side


class ScannerTests(unittest.TestCase):
    def test_types_are_qualified_and_declarations_are_not_types(self):
        found = side(
            a="""
            namespace RE
            {
                class Forward;
                enum class Opaque : std::int32_t;
                namespace ActorKill { struct Event { std::uint32_t a; }; }
                class __declspec(novtable) alignas(0x08) Outer :
                    public Base<int, 3>,  // 00
                    public Other          // 10
                {
                public:
                    enum class Flag { kA };
                    struct Inner final { int x; };
                };
                template <class T, class U = std::less<T>>
                class Box { T value; };
            }
            """
        )
        self.assertEqual(set(found.types), {"ActorKill::Event", "Outer", "Outer::Flag", "Outer::Inner", "Box"})
        self.assertEqual(found.types["Outer::Flag"].kind, "enum class")
        self.assertTrue(found.types["Box"].template)

    def test_a_nested_class_defined_outside_keeps_its_outer_name(self):
        found = side(
            a="""
            namespace RE
            {
                class Outer { public: class Inner; };
                class Outer::Inner { public: static Inner* GetSingleton() { return nullptr; } };
            }
            """
        )
        self.assertIn("Outer::Inner::GetSingleton", {f"{function.owner}::{function.name}" for function in found.library.functions})

    def test_enumerator_values(self):
        values = cpp.parse_enumerators("kA, kB = 1 << 4, kC, kD = kB | kC, kE = 0X9u, kF = static_cast<std::underlying_type_t<E>>(-1), kG = sizeof(int),")
        self.assertEqual(values, {"kA": 0, "kB": 16, "kC": 17, "kD": 17, "kE": 9, "kF": -1, "kG": "sizeof(int)"})

    def test_members_offsets_and_slots(self):
        found = side(
            a="""
            class A
            {
            public:
                virtual ~A();                                  // 00
                virtual void Foo(int a_x, B<int, 2>& a_y) = 0;  // 0x1A
                void Bar() override { return; }                // 03
                static constexpr auto FORM_ID{ ENUM_FORM_ID::kACHR };
                static void* operator new(std::size_t);
                // members
                std::uint32_t count{ 0 };       // 10
                BSTArray<T*>  items;            // 018
                void (*callback)(int);          // 30
                std::byte     pad[0x10];        // 38
                float         plain;
            };
            """
        )
        self.assertEqual([(m.name, m.offset) for m in found.types["A"].members], [("count", 0x10), ("items", 0x18), ("callback", 0x30), ("pad", 0x38), ("plain", None)])
        self.assertEqual(found.types["A"].constants["FORM_ID"], "ENUM_FORM_ID::kACHR")
        methods = {f.name: f for f in found.methods["A"]}
        self.assertEqual((methods["Foo"].slot, methods["Foo"].params), (0x1A, ["int a_x", "B<int, 2>& a_y"]))
        self.assertEqual(methods["Bar"].slot, 3)

    def test_constructor_initializers_and_operators(self):
        found = side(
            a="""
            class A
            {
                A(int a_x) noexcept :
                    x{ a_x }, y{ 2 }
                { Init(); }
                bool operator()(int a_i) const { return a_i; }
                A& operator=(const A&) = default;
                bool operator==(const A& a_rhs) const;
                int x;
                int y;
            };
            void A::Out(int a_z) { x = a_z; }
            """
        )
        methods = {f.name: f for f in found.methods["A"]}
        self.assertIn("Init();", methods["A"].body)
        self.assertEqual(methods["operator()"].params, ["int a_i"])
        self.assertTrue({"operator=", "operator==", "Out"} <= set(methods))
        self.assertEqual([m.name for m in found.types["A"].members], ["x", "y"])

    def test_both_branches_of_a_conditional_are_read(self):
        found = side(
            a="""
            #ifdef VR
            class A : public V {
            #else
            class A : public F {
            #endif
                int x;  // 08
            };
            class B { int y; };
            #if X
            static_assert(sizeof(B) == 0x10);
            #else
            static_assert(sizeof(B) == 16 + 8 || true);
            static_assert(sizeof(B) == 0x18);
            #endif
            """
        )
        self.assertEqual(set(found.types), {"A", "B"})
        self.assertEqual([(name, size) for name, size, _, _ in found.library.sizes], [("B", 0x10), ("B", 0x18)])

    def test_comments_and_strings_are_not_code(self):
        found = side(a='/* class No { */ class A { const char* s = "}; class Never {"; /* } */\n int x;  // 08 }\n };')
        self.assertEqual(set(found.types), {"A"})
        self.assertEqual([(m.name, m.offset) for m in found.types["A"].members], [("s", None), ("x", 8)])

    def test_normalize_ignores_comments_and_spacing(self):
        self.assertEqual(cpp.normalize("int  x;  // 08\n\tint y;"), cpp.normalize("int x; /* a */ int y;  // 0C"))


if __name__ == "__main__":
    unittest.main()
