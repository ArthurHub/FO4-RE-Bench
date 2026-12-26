"""The comparison of a class's reflection with its declaration, on made-up classes: no exe and no compiler."""

import unittest

from tools.HavokReflection import check
from tools.HavokReflection.reflection import Class, Constants, Enum, Member, enum_of
from tools.VRLayoutCheck.headers import Declared
from tools.VRLayoutCheck.headers import Member as Declaration


def reflected(*members: Member, size: int = 0x20) -> Class:
    """
    A reflected class with these members.
    """
    return Class("hkThing", "", size, 0, 0, 0, members=list(members))


def declared(*members: tuple[int, int, str], size: int = 0x20) -> Declared:
    """
    The library's declaration of it, from each member's offset, size and name.
    """
    return Declared("hkThing", size, [Declaration(offset, width, name, "", "hkThing") for offset, width, name in members])


class CheckClass(unittest.TestCase):
    def check(self, member: Member, *here: tuple[int, int, str], size: int = 0x20) -> check.Result:
        return check.check_class(reflected(member), declared(*here, size=size))

    def test_a_member_in_its_place_agrees(self):
        found = self.check(Member("bodyId", 8, 4, "uint32"), (8, 4, "bodyID"))
        self.assertEqual((found.agreed, found.wrong, found.look, found.unnamed), (1, [], [], []))

    def test_another_size_of_the_class_is_wrong(self):
        self.assertEqual(self.check(Member("a", 8, 4, "real"), (8, 4, "a"), size=0x28).wrong, ["size 0x28, the exe says 0x20"])

    def test_a_member_at_another_offset_is_wrong(self):
        self.assertEqual(self.check(Member("mass", 8, 4, "real"), (12, 4, "mass")).wrong, ["8 mass (real, 0x4 bytes): mass is declared at C"])

    def test_a_member_of_another_size_is_wrong(self):
        self.assertEqual(self.check(Member("mass", 8, 2, "half"), (8, 4, "mass")).wrong, ["8 mass (half, 0x2 bytes): declared with 0x4 bytes"])

    def test_an_array_declared_as_a_pointer_and_a_count_is_for_a_look(self):
        found = self.check(Member("items", 8, 16, "simplearray"), (8, 8, "items"), (16, 4, "numItems"))
        self.assertFalse(found.wrong)
        self.assertIn("then numItems", found.look[0])

    def test_another_name_is_for_a_look_and_a_filler_has_none(self):
        self.assertIn("declared as weight at 8", self.check(Member("mass", 8, 4, "real"), (8, 4, "weight")).look[0])
        self.assertEqual(self.check(Member("mass", 8, 4, "real"), (0, 16, "unk00")).unnamed, ["8 mass (real, 0x4 bytes): unk00"])


class CheckEnum(unittest.TestCase):
    KINDS = Enum("Kind", [("KIND_NONE", 0), ("KIND_FAST", 1), ("KIND_ALL", -1)])

    def test_the_same_values_agree(self):
        self.assertEqual(check.check_enum(self.KINDS, {"kNone": 0, "kFast": 1, "kAll": 0xFFFFFFFF}), [])

    def test_another_value_and_a_lacking_enumerator_are_found(self):
        found = check.check_enum(self.KINDS, {"kNone": 0, "kFast": 2})
        self.assertEqual(found, ["kFast is 2, the exe says KIND_FAST = 1", f"no enumerator for KIND_FAST = 1, KIND_ALL = {0xFFFFFFFF}"])


class Reading(unittest.TestCase):
    def test_names_are_the_same_however_they_are_nested(self):
        layouts = {"hkpHingeConstraintData::Atoms": declared(), "hkOther": declared()}
        self.assertEqual(check.pairs({"hkpHingeConstraintDataAtoms": reflected()}, layouts), {"hkpHingeConstraintDataAtoms": "hkpHingeConstraintData::Atoms"})

    def test_an_enum_by_its_members_name(self):
        enums = [Enum("Type"), Enum("Flags")]
        self.assertEqual([enum_of(name, enums) for name in ("type", "bodyFlags", "other")], ["Type", "Flags", ""])

    def test_a_register_keeps_no_more_than_was_written(self):
        state = Constants()
        state.set("rax", 0x1122334455667788)
        self.assertEqual(state.registers["rax"], 0x1122334455667788)
        state.set("eax", 0x1122334455667788)
        self.assertEqual(state.registers["rax"], 0x55667788)
        state.set("al", 1)
        self.assertNotIn("rax", state.registers)


if __name__ == "__main__":
    unittest.main()
