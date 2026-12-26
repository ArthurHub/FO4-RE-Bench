"""Reproduces the counts by hand of two address files, at the commits they were measured at.

That count took the distinct 5 to 8 digit hex numbers of a file, comments included, from 0x1000 up to a rough end
of the image, 0x6800000. The index must hold each of them, and the ones between there and the real end. It finds more of ROCK's in
FO4-CommonLib: the old pattern skipped an ID kept as a named constant (`REL::ID SetTransformID{ … }`), and took
one from a comment.
"""

import re
import unittest

from tools.LibxseSync import compare, trees
from tools.ModREIndex import engine, scan
from tools.ModREIndex.image import EXE, Image

COMMONLIB = "1249f7a"
# the old count's own patterns for FO4-CommonLib: the IDs the CSV is asked for, and any hex number outside the ID tables
OLD_IDS = (re.compile(r"REL::RelocationID\s*[({]\s*(\d+)\s*,\s*\d+\s*(?:,\s*(\d+))?"), re.compile(r"REL::ID\s*[({]\s*(\d+)(\s*)[)}]"))
OLD_HEX = re.compile(r"0x([0-9A-Fa-f]{5,7})\b")
FILES = {
    "ROCK": ("ROCK", "9061ab32", "src/physics-interaction/native/havok/HavokOffsets.h", 147, 44, 47),
    "True Scopes": ("Fo4VR-True-Scopes", "2e06b23", "src/TrueScopes/Addresses.h", 46, 3, 3),
}


@unittest.skipUnless(EXE.is_file() and trees.SOURCES.is_file(), "needs inputs/ (tools/setup_inputs.py)")
class Baseline(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.ids = engine.read_vr_ids()
        tree = trees.read_commonlib(COMMONLIB)
        cls.members = engine.commonlib_members(compare.load(tree), cls.ids)
        cls.old = {int(digits, 16) for path, text in tree.files.items() if not path.endswith("_IDs.h") for digits in OLD_HEX.findall(text)}
        for match in (match for text in tree.files.values() for pattern in OLD_IDS for match in pattern.finditer(text)):
            cls.old.add(cls.ids.get(int((match.group(2) or "").strip() or match.group(1)), 0))
        cls.evidence = scan.Evidence(Image(), set(cls.ids.values()))
        try:
            cls.library = trees.source_path("mod_library") / "github-repos" / "gold"
        except trees.SourceError as missing:
            raise unittest.SkipTest(str(missing)) from missing

    def test_the_known_counts(self):
        for name, (repo, commit, path, count, old_shared, shared) in FILES.items():
            with self.subTest(name):
                text = trees.git(self.library / repo, "show", f"{commit}:{path}").decode("utf-8").replace("\r\n", "\n")
                numbers = {int(digits, 16) for digits in re.findall(r"0x([0-9A-Fa-f]{5,8})\b", text)}
                counted = {number for number in numbers if 0x1000 <= number < 0x6800000}
                self.assertEqual(len(counted), count)
                self.assertEqual(len(counted & self.old), old_shared)
                self.assertEqual(len(counted & self.members.keys()), shared)
                found = {item.rva for item in scan.scan_source(self.evidence, path, text)}
                missed = {hex(number) for number in numbers if self.evidence.in_image(number)} - {hex(rva) for rva in found}
                self.assertEqual(missed, set())


if __name__ == "__main__":
    unittest.main()
