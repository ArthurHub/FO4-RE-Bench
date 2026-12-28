"""That every way the headers write a site is read, and that nothing else passes unnoticed."""

import textwrap
import unittest

from tools.SiteCheck import sites

HEADER = """
    namespace RE::HookSites
    {
        // A CallSite in a comment is no declaration.
        struct CallSite
        {
            constexpr CallSite(REL::VariantID a_function);
            REL::VariantID function;
        };
        struct PatchSite
        {
            REL::VariantBytes expected;
        };
        namespace detail
        {
            inline constexpr std::uint8_t PATH[]{ 'a', '\\\\', 0x2E, 0 };
        }
        BODY
    }
"""
CALL = """inline constexpr CallSite Tick{
            REL::VariantID(11, 12, 0x1000, 14),  // Main, not { REL::VariantID(1, 2, 3), VR: tested
            REL::VariantOffset(0x1, 0x2, 0x3),
            REL::VariantID(21, 0, 0x2000)
        };"""


def read(body: str) -> sites.Found:
    """
    What is read from a header with this in its namespace.
    """
    return sites.read({"HookSites.h": textwrap.dedent(HEADER).replace("BODY", body)})


class Read(unittest.TestCase):
    def one(self, body: str) -> sites.Site:
        found = read(body)
        self.assertEqual((found.unread, len(found.sites)), ([], 1))
        return found.sites[0]

    def test_a_call_site_with_a_value_of_its_own_on_ae_and_without(self):
        site = self.one(CALL)
        self.assertEqual((site.name, site.kind, site.line), ("HookSites::Tick", "call", 18))
        self.assertEqual(site.function, {"og": 11, "ng": 12, "vr": 0x1000, "ae": 14})
        self.assertEqual(site.offset, {"og": 1, "ng": 2, "vr": 3, "ae": 2})
        self.assertEqual(site.target, {"og": 21, "ng": 0, "vr": 0x2000, "ae": 0})

    def test_a_patch_site(self):
        site = self.one('inline constexpr PatchSite Gate{ REL::VariantID(1, 2, 3), REL::VariantOffset(0, 0, 0), REL::VariantBytes("74 72", "0f 84"\n " B7", "") };')
        self.assertEqual((site.name, site.kind), ("HookSites::Gate", "patch"))
        self.assertEqual(site.expected, {"og": b"\x74\x72", "ng": b"\x0f\x84\xb7", "vr": b"", "ae": b"\x0f\x84\xb7"})

    def test_vrs_own_sites(self):
        self.assertEqual(self.one("inline constexpr CallSite Wand{ 0x10, 0x20 };").target, {"vr": 0x20})
        site = self.one("inline constexpr PatchSite Path{ 0x10, detail::PATH, 5 };")
        self.assertEqual((site.function, site.offset, site.expected), ({"vr": 0x10}, {"vr": 0}, {"vr": b"a\\.\0"}))
        self.assertEqual((site.padding, site.back), (5, {"vr": 5}))

    def test_flats_own_sites_say_nothing_about_vr(self):
        site = self.one("inline constexpr PatchSite Path{ REL::RelocationID(1, 2), REL::VariantOffset(3, 4, 0), detail::PATH, 5, REL::VariantOffset(5, 0x69, 0) };")
        self.assertEqual((site.function, site.offset), ({"og": 1, "ng": 2, "ae": 2}, {"og": 3, "ng": 4, "ae": 4}))
        self.assertEqual((site.back["og"], site.back["ae"]), (5, 0x69))

    def test_what_cant_be_read_is_reported(self):
        cases = {
            "a number": CALL.replace("0x1,", "OFFSET,"),
            "too few values": CALL.replace("(21, 0, 0x2000)", "(21, 0)"),
            "another type": CALL.replace("REL::VariantID(21", "REL::Offset(21"),
            "no callee": "inline constexpr CallSite Tick{ REL::VariantID(1, 2, 3), REL::VariantOffset(1, 2, 3) };",
            "nothing": "inline constexpr CallSite Tick{};",
            "one value more": CALL.replace("0x2000)", "0x2000), 5"),
            "half a byte": 'inline constexpr PatchSite Gate{ REL::VariantID(1, 2, 3), REL::VariantOffset(0, 0, 0), REL::VariantBytes("7", "", "") };',
            "bytes from elsewhere": "inline constexpr PatchSite Path{ 0x10, detail::OTHER };",
            "a preprocessor line": CALL.replace("REL::VariantOffset(", "\n#ifdef X\n REL::VariantOffset("),
            "an assignment": "inline constexpr CallSite Tick = Make(1);",
            "an array": "inline constexpr CallSite TICKS[]{ { 0x10, 0x20 } };",
            "a function's parameter": "void Hook(const CallSite& a_site);",
            "a brace that never closes": "inline constexpr CallSite Tick{ 0x10, 0x20 ",
            "a new kind of site": "inline constexpr JumpSite Jump{ 0x10, 0x20 };",
        }
        for what, body in cases.items():
            with self.subTest(what):
                found = read(body)
                self.assertEqual((len(found.sites), len(found.unread)), (0, 1))

    def test_another_name_for_a_site(self):
        old = "namespace RE::FlatHookSites\n{\n using HookSites::CallSite;\n using HookSites::Tick;\n consteval CallSite OnFlat(CallSite a_site) { return a_site; }\n BODY\n}\n"
        files = {"HookSites.h": textwrap.dedent(HEADER).replace("BODY", CALL)}
        found = sites.read(files | {"Old.h": old.replace("BODY", "inline constexpr CallSite Old = OnFlat(HookSites::Tick);")})
        self.assertEqual((len(found.sites), found.unread), (1, []))
        self.assertEqual(found.aliases, [("Old.h", 6, "CallSite", "Old", "HookSites::Tick")])
        for wrong in ("CallSite Old = OnFlat(HookSites::Gone);", "PatchSite Old = OnFlat(HookSites::Tick);", "CallSite Old(0x10, 0x20);"):
            with self.subTest(wrong):
                self.assertEqual(len(sites.read(files | {"Old.h": old.replace("BODY", f"inline constexpr {wrong}")}).unread), 1)

    def test_another_name_for_a_site_of_the_same_header_is_read(self):
        """
        `CallSite Same = Tick;` is Tick once more, and what it names has to be a site.
        """
        header = textwrap.dedent(HEADER)
        found = sites.read({"HookSites.h": header.replace("BODY", CALL + "\n\tinline constexpr CallSite Same = Tick;")})
        self.assertEqual((len(found.sites), found.unread), (1, []))
        self.assertEqual([alias[2:] for alias in found.aliases], [("CallSite", "Same", "HookSites::Tick")])
        found = sites.read({"HookSites.h": header.replace("BODY", CALL + "\n\tinline constexpr CallSite Same = Gone;")})
        self.assertEqual(len(found.unread), 1)

    def test_a_site_declared_anywhere_is_read(self):
        found = sites.read({"a.h": "namespace RE\n{\n inline constexpr HookSites::CallSite Far{ 0x10, 0x20 };\n}\n", "b.h": "// CallSite\nint x;\n"})
        self.assertEqual(([site.name for site in found.sites], found.unread), (["RE::Far"], []))


if __name__ == "__main__":
    unittest.main()
