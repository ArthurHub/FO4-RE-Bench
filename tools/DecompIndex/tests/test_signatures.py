"""Declarations beside signatures of the source tree."""

import unittest

from tools.DecompIndex.signatures import Judge, read_signature, their_shape
from tools.LibxseSync.tests.support import side
from tools.ReturnCheck.declared import Types
from tools.VRLayoutCheck.headers import Declared

HEADER = """
namespace RE
{
    using ObjectRefHandle = BSPointerHandle<TESObjectREFR>;
    class Actor : public TESObjectREFR
    {
    public:
        Actor(int a_kind);
        bool Resize(std::uint32_t a_size);
        void Reward(float a_amount, TESObjectREFR* a_weapon);
        void Shoot(Actor* a_target);
        void Aim(NiPoint3 a_hit, const NiPoint3& a_from);
        void Follow(const ObjectRefHandle& a_who);
        void Leave(ObjectRefHandle a_who);
        void Name(BSFixedString a_name);
        void Print(const char* a_text, std::va_list a_values);
        void Open(void* a_door);
        void Wait(float a_seconds);
        Text Describe();
        static bool Compare(Actor* a_one, Actor* a_other);
    };
}
"""
LAYOUTS = {
    "Actor": Declared("Actor", 0x490, bases=[("TESObjectREFR", 0)]), "TESObjectREFR": Declared("TESObjectREFR", 0x110), "TESObjectWEAP": Declared("TESObjectWEAP", 0x2D0),
    "TESObjectDOOR": Declared("TESObjectDOOR", 0x100), "NiPoint3": Declared("NiPoint3", 0xC), "BSPointerHandle": Declared("BSPointerHandle", 4),
    "BSFixedString": Declared("BSFixedString", 8), "Text": Declared("Text", 0x20),
}


class Read(unittest.TestCase):
    def test_a_member(self):
        read = read_signature("public: bool __cdecl Actor::Resize(unsigned int,class NiPoint3 const & __ptr64) __ptr64")
        self.assertEqual(("Actor::Resize", "bool", ("unsigned int", "class NiPoint3 const &"), False), (read.name, read.returns, read.params, read.spelled))

    def test_one_that_is_static_or_no_member(self):
        self.assertTrue(read_signature("public: static void __cdecl Actor::Find(void)").spelled)
        read = read_signature("void __cdecl Actor::Find(class Actor *)")
        self.assertEqual((("class Actor *",), True), (read.params, read.spelled))

    def test_a_constructor_has_no_result(self):
        read = read_signature("public: __cdecl Actor::Actor(int)")
        self.assertEqual(("", True), (read.returns, read.is_constructor))
        self.assertFalse(read_signature("public: void __cdecl Actor::Reward(int)").is_constructor)

    def test_a_function_pointer_and_a_template_among_the_arguments(self):
        read = read_signature("void __cdecl Sort(class BSTArray<int,class Allocator> &,bool (__cdecl*)(int,int),int)")
        self.assertEqual(3, len(read.params))
        self.assertEqual("()", their_shape(read.params[1]).target)

    def test_data(self):
        self.assertIsNone(read_signature("class Actor * gPlayer"))

    def test_shapes(self):
        self.assertEqual(("pointer", "Actor"), (their_shape("class Actor const *").kind, their_shape("class Actor const *").target))
        self.assertEqual(("number", 8), (their_shape("unsigned __int64").kind, their_shape("unsigned __int64").width))
        self.assertEqual("enum", their_shape("enum ORDER").kind)
        self.assertEqual("void", their_shape("void").kind)


class Judged(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.side = side(RE__Actor=HEADER)
        cls.judge = Judge(Types(cls.side, LAYOUTS))

    def rules(self, name: str, text: str, made_up: bool = False) -> list[str]:
        """
        The rules the declaration of this name breaks against a signature.
        """
        function = next(item for item in self.side.library.functions if item.name == name)
        return [rule for rule, _ in self.judge.judge(function, read_signature(text), made_up)]

    def test_the_same(self):
        self.assertEqual([], self.rules("Resize", "public: bool __cdecl Actor::Resize(unsigned int)"))
        self.assertEqual([], self.rules("Reward", "public: void __cdecl Actor::Reward(float,class TESObjectREFR *)"))

    def test_this_spelled_out(self):
        self.assertEqual([], self.rules("Resize", "bool __cdecl Actor::Resize(class Actor *,unsigned int)"))

    def test_a_member_there_and_static_here(self):
        self.assertEqual(["this"], self.rules("Compare", "public: bool __cdecl Actor::Compare(class Actor *,class Actor *)"))

    def test_a_constructor(self):
        self.assertEqual([], self.rules("Actor", "public: __cdecl Actor::Actor(int)"))

    def test_a_result_through_a_hidden_buffer(self):
        self.assertEqual([], self.rules("Describe", "public: class Text __cdecl Actor::Describe(void)"))
        self.assertEqual([], self.rules("Describe", "class Text * __cdecl Actor::Describe(class Actor *,class Text *)"))

    def test_a_handle_by_value_and_by_reference(self):
        self.assertEqual([], self.rules("Follow", "public: void __cdecl Actor::Follow(class BSPointerHandle<class TESObjectREFR> const &)"))
        self.assertEqual([], self.rules("Follow", "public: void __cdecl Actor::Follow(class BSPointerHandle<class TESObjectREFR>)"))
        # by value FO4-CommonLib's handle is in the register itself, where the game has an address
        self.assertEqual(["kind"], self.rules("Leave", "public: void __cdecl Actor::Leave(class BSPointerHandle<class TESObjectREFR> const &)"))

    def test_a_list_of_values(self):
        self.assertEqual([], self.rules("Print", "public: void __cdecl Actor::Print(char const *,char *)"))

    def test_a_result_on_one_side(self):
        self.assertEqual(["result"], self.rules("Resize", "public: void __cdecl Actor::Resize(unsigned int)"))
        self.assertEqual(["result"], self.rules("Wait", "public: bool __cdecl Actor::Wait(float)"))

    def test_another_number_of_arguments(self):
        self.assertEqual(["count"], self.rules("Resize", "public: bool __cdecl Actor::Resize(unsigned int,bool)"))

    def test_an_argument_of_another_kind(self):
        self.assertEqual(["kind"], self.rules("Wait", "public: void __cdecl Actor::Wait(unsigned int)"))

    def test_another_class(self):
        # Actor::RewardExperience: the weapon's form, declared as a reference
        self.assertEqual(["class"], self.rules("Reward", "public: void __cdecl Actor::Reward(float,class TESObjectWEAP *)"))
        self.assertEqual(["spelled"], self.rules("Reward", "public: void __cdecl Actor::Reward(float,class Unheard *)"))
        self.assertEqual([], self.rules("Reward", "public: void __cdecl Actor::Reward(float,class TESObjectWEAP *)", made_up=True))

    def test_a_base_of_the_class(self):
        self.assertEqual(["related"], self.rules("Shoot", "public: void __cdecl Actor::Shoot(class TESObjectREFR *)"))

    def test_a_class_for_an_untyped_pointer(self):
        self.assertEqual(["untyped"], self.rules("Open", "public: void __cdecl Actor::Open(class TESObjectDOOR *)"))

    def test_a_copy_the_function_writes_to(self):
        # Actor::GetClosestBone: the hit point is given back
        self.assertEqual(["written"], self.rules("Aim", "public: void __cdecl Actor::Aim(class NiPoint3 &,class NiPoint3 const &)"))

    def test_a_string_by_value_and_by_reference(self):
        # the function destroys the copy it is given, and not what a reference names
        self.assertEqual(["owned"], self.rules("Name", "public: void __cdecl Actor::Name(class BSFixedString const &)"))


if __name__ == "__main__":
    unittest.main()
