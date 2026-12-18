"""Which numbers the scanner takes for VR addresses, and what it calls them."""

import unittest

from tools.ModREIndex.tests.support import CALL, DATA, FUNCTION, found, found_in_doc


class Accepted(unittest.TestCase):
    def test_constant_and_relocation(self):
        self.assertEqual(found("constexpr std::uintptr_t kHookSite = 0x0D8445D;"), [(0xD8445D, "code", "kHookSite")])
        self.assertEqual(found("REL::Relocation<Fn> SetMotion{ REL::Offset(0x1df95b0) };"), [(0x1DF95B0, "code", "SetMotion")])
        self.assertEqual(found("RelocAddr <_Additem> Additem(0x1487c90);"), [(0x1487C90, "code", "Additem")])

    def test_several_constants_on_one_line(self):
        self.assertEqual([name for _, _, name in found("constexpr std::uintptr_t kPush=0x105A780,kLoad=0x1D0DEE0;")], ["kPush", "kLoad"])

    def test_the_sum_of_an_address_and_an_offset(self):
        self.assertEqual(found("Patch<0x02020ab + 0x0C>::Install(code.data(), 1);")[0][0], 0x2020B7)

    def test_absolute_addresses_and_ghidra_names(self):
        self.assertEqual(found("// GameScript::Modify (0x141488a00), then FUN_140efaa60"), [(0x1488A00, "comment", "GameScript::Modify"), (0xEFAA60, "comment", "")])

    def test_a_bare_number_needs_the_exe(self):
        text = f"install(1, {FUNCTION:#x}); install(2, {CALL:#x}); install(3, 0xD84BD4);"
        self.assertEqual([rva for rva, _, _ in found(text)], [FUNCTION, CALL])
        self.assertEqual([rva for rva, _, _ in found("install(3, 0xD84BD4);", known={0xD84BD4})], [0xD84BD4])

    def test_expected_bytes_must_be_the_exes(self):
        self.assertEqual(len(found("check(0xD84BD1, std::array<std::uint8_t, 3>{ 0x4B, 0x25, 0x07 });")), 1)
        self.assertEqual(found("check(0xD84BD1, std::array<std::uint8_t, 3>{ 0x4B, 0x25, 0x08 });"), [])


class LeftOut(unittest.TestCase):
    def test_form_ids_flags_and_small_offsets(self):
        self.assertEqual(found('Row{ "Fallout4.esm", 0x1DF7120, 16.0f };'), [])
        self.assertEqual(found("case 0x000D1EB0: return Icon::GaussRifle;"), [])
        self.assertEqual(found("flags = 0x2000000; kMax = 0x58;"), [])

    def test_a_displacement_in_an_operand(self):
        self.assertEqual(found("// MOVSS XMM6,[RIP+0x0350335A] loads it"), [])

    def test_flat_addresses(self):
        self.assertEqual(found("constexpr std::uintptr_t kChange_OG = 0x00D8C470u;"), [])
        self.assertEqual([rva for rva, _, _ in found("// VR 0x14054B7E0 and flat 1.10.163 (0x140560D00), 1.10.984 (0x1405C4B70)")], [0x54B7E0])

    def test_comments_of_a_mod_that_cites_another_game(self):
        self.assertEqual(found("target{ REL::Offset(0x1445d20) }; // Skyrim 0x149ACCA0", comments=False), [(0x1445D20, "code", "")])


class MixedMods(unittest.TestCase):
    TABLES = "constexpr Offsets kOffsetsOG{\n  .find = 0x1491EF0,\n};\nconstexpr Offsets kOffsetsVR{\n  .find = 0x1DF7120,\n};\n"

    def test_only_what_is_under_a_vr_label(self):
        self.assertEqual(found(self.TABLES, mixed=True), [(FUNCTION, "code", "find")])
        self.assertEqual(found(f"call({FUNCTION:#x});", mixed=True), [])
        self.assertEqual(found(f"{{ RUNTIME_VR_VERSION_1_2_72, {FUNCTION:#x} }}", mixed=True)[0][0], FUNCTION)

    def test_an_include_is_no_label(self):
        self.assertEqual(found("#include <F4SE/F4SE.h>\nnamespace a {\nconstexpr std::uintptr_t kScale = 0x3718110;\n}")[0][0], 0x3718110)


class Docs(unittest.TestCase):
    def test_a_rows_name(self):
        row = "| Site | Target |\n|---|---|\n| `0xD84BD0` | `0x1DF7120` `bhkWorld::SetDeltaTime` |\n| `kPlayer` | `0x5B043F0` |\n"
        self.assertEqual(found_in_doc(row), [(CALL, ""), (FUNCTION, "bhkWorld::SetDeltaTime"), (DATA, "kPlayer")])

    def test_columns_of_other_runtimes(self):
        table = "| Function | OG | VR |\n|---|---|---|\n| `Find` | `0x1491EF0` | `0x1DF7120` |\n"
        self.assertEqual(found_in_doc(table, mixed=True), [(FUNCTION, "Find")])
        self.assertEqual(found_in_doc("| FormID | Name |\n|---|---|\n| `0x1DF7120` | `Caps` |\n"), [])


if __name__ == "__main__":
    unittest.main()
