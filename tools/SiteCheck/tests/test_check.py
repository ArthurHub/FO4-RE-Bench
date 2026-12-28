"""That a wrong byte, a wrong callee and a missing site are found, on a made-up exe."""

import contextlib
import io
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.Disasm.tests.support import MadeImage, call
from tools.SiteCheck import check, site_check
from tools.SiteCheck.sites import Site

# 0x1000: `je +0x72`, a call of 0x1020, a jump to it, a call of 0x1021. 0x1020: returns, with int3 around
FIRST = b"\x74\x72" + call(0x1002, 0x1020) + b"\xe9" + struct.pack("<i", 0x1020 - 0x100C) + call(0x100C, 0x1021)
IMAGE = MadeImage(FIRST.ljust(0x20, b"\xcc") + b"\xc3", b"text", [(0x1000, 0x1000 + len(FIRST))])
FLAT = check.Game("og", IMAGE, {1: 0x1000, 2: 0x1020})
VR = check.Game("vr", IMAGE)


def call_site(function: int = 1, offset: int = 2, target: int = 2, runtime: str = "og") -> Site:
    """
    A call site on one version.
    """
    return Site("HookSites::Tick", "call", "HookSites.h", 7, {runtime: function}, {runtime: offset}, target={runtime: target})


def patch_site(expected: bytes, function: int = 1, offset: int = 0, **more: object) -> Site:
    """
    A patch site on 1.10.163.
    """
    return Site("HookSites::Gate", "patch", "HookSites.h", 8, {"og": function}, {"og": offset}, expected={"og": expected}, **more)


class Judge(unittest.TestCase):
    def failed(self, site: Site, says: str, game: check.Game = FLAT) -> None:
        found = check.judge(site, game)
        self.assertEqual((found.state, len(found.problems)), ("failed", 1))
        self.assertIn(says, found.problems[0])

    def test_sites_that_hold(self):
        for site, game, address in (
            (call_site(), FLAT, 0x1002),
            (call_site(0x1000, 2, 0x1020, "vr"), VR, 0x1002),
            (patch_site(b"\x74\x72"), FLAT, 0x1000),
            (patch_site(b"\xc3", 2, padding=5, back={"og": 5}), FLAT, 0x1020),
        ):
            found = check.judge(site, game)
            self.assertEqual((found.state, found.address, found.problems), ("passed", address, []))

    def test_a_wrong_callee(self):
        self.failed(call_site(offset=0xC), "goes to 0x1021, stated ID 2 at 0x1020")
        self.failed(call_site(0x1000, 2, 0x1021, "vr"), "goes to 0x1020, stated 0x1021", VR)
        self.failed(call_site(target=9), "no ID 9 of the callee")
        self.failed(call_site(target=0), "no callee")

    def test_a_wrong_offset_and_a_jump(self):
        self.failed(call_site(offset=3), "no call: ")
        self.failed(call_site(offset=0x5000), "no call: nothing there")
        self.failed(call_site(offset=7), "a jump to the callee")

    def test_a_wrong_byte(self):
        self.failed(patch_site(b"\x74\x73"), "74 72, stated 74 73")
        self.failed(patch_site(b"", 1), "no bytes stated")
        self.failed(patch_site(b"\0", offset=0x5000), "nothing there")

    def test_wrong_padding(self):
        self.failed(patch_site(b"\xc3", 2, padding=16, back={"og": 16}), "stated 16 bytes of int3")
        self.failed(patch_site(b"\xc3", 2, padding=5), "but not where")

    def test_a_missing_site(self):
        self.failed(call_site(9), "no ID 9 of the function")
        self.assertEqual(check.judge(call_site(0, 0), FLAT).state, "absent")
        self.assertEqual(check.judge(call_site(), VR).state, "absent")
        self.failed(call_site(0, 2), "no function, but an offset")
        self.failed(patch_site(b"\x74", 0), "no function, but bytes")


class CommandLine(unittest.TestCase):
    """
    The exit code, with a library of one header and the made-up exe.
    """

    SITE = "namespace RE::HookSites\n{\n\tinline constexpr CallSite Tick{ REL::VariantID(1, 0, 0), REL::VariantOffset(2, 0, 0), REL::VariantID(2, 0, 0) };\n}\n"

    def main(self, header: str) -> tuple[int, str]:
        with tempfile.TemporaryDirectory() as name:
            tree = site_check.trees.Tree("made", "1234567", "2000-01-01", False, {"HookSites.h": header})
            output = io.TextIOWrapper(io.BytesIO(), encoding="utf-8")
            arguments = ["site_check.py", "--runtime", "og", "--commonlib", str(Path(name))]
            with mock.patch.object(sys, "argv", arguments), mock.patch.object(check, "load", lambda _: FLAT):
                with mock.patch.object(site_check.trees, "read_tree", lambda *_: tree), contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
                    code = site_check.main()
            output.seek(0)
            return code, output.read()

    def test_the_exit_code(self):
        code, text = self.main(self.SITE)
        self.assertEqual((code, text.splitlines()[-1]), (0, "PASSED"))
        self.assertIn("1.10.163: 1 of 1 call sites hold", text)
        code, text = self.main(self.SITE.replace("(2, 0, 0),", "(3, 0, 0),"))
        self.assertEqual((code, text.splitlines()[-1]), (1, "FAILED: 1 problems"))
        self.assertIn("HookSites.h:3 HookSites::Tick on 1.10.163 at 0x1003: no call", text)

    def test_a_declaration_that_cant_be_read_fails(self):
        code, text = self.main(self.SITE.replace("(2, 0, 0),", "(A, 0, 0),"))
        self.assertEqual(code, 1)
        self.assertIn("HookSites.h:3 can't be read", text)

    def test_no_declaration_at_all_is_an_error(self):
        code, text = self.main("int x;\n")
        self.assertEqual(code, 2)
        self.assertIn("no hook or patch site", text)


if __name__ == "__main__":
    unittest.main()
