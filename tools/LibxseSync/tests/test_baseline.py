"""The counts of the gap analysis this tool replaces, reproduced at its two commits, and where the tool counts more.

Skipped where inputs/sources.toml isn't set up.
"""

import re
import unittest
from collections import Counter

from tools.LibxseSync import compare, history, trees

LIBXSE, COMMONLIB = "5bf0ee91", "ed2c2f6"

# the gap analysis's own patterns (its Appendix A): types by bare name, and IDs written as `{ n }` only
OLD_TYPE = re.compile(
    r"^\s*(?:template\s*<[^>]*>\s*)?(class|struct|enum class|enum)\s+"
    r"(?:__declspec\(\w+\)\s+)?(?:alignas\([^)]*\)\s+)?([A-Za-z_]\w*)\s*(?:final\s*)?(?::(?!:)|\{|$)",
    re.M,
)
OLD_ID = re.compile(r"inline\s+constexpr\s+REL::ID\s+(\w+)\s*\{\s*(\d+)\s*\}")


def old_types(tree: trees.Tree) -> dict[str, str]:
    """
    The bare type names the gap analysis's pattern finds, with the first kind each is written as.
    """
    found: dict[str, str] = {}
    for path, text in tree.files.items():
        if path.endswith((".h", ".hpp")):
            for match in OLD_TYPE.finditer(text):
                found.setdefault(match.group(2), match.group(1))
    return found


class BaselineTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            cls.libxse = compare.load(trees.read_libxse(LIBXSE))
            cls.commonlib = compare.load(trees.read_commonlib(COMMONLIB))
        except trees.SourceError as error:
            raise unittest.SkipTest(str(error)) from error
        same, moved, cls.missing = compare.match_types(cls.libxse, cls.commonlib)
        cls.pairs = {**same, **moved}
        cls.entries = compare.read_ids(cls.libxse.tree)
        cls.bound = compare.numbers(cls.commonlib.tree)

    def test_the_gap_analysis_counts(self):
        ours = old_types(self.commonlib.tree)
        kinds = Counter(kind for name, kind in old_types(self.libxse.tree).items() if name not in ours)
        self.assertEqual(kinds, {"class": 435, "enum class": 198, "struct": 33, "enum": 10})
        ids = [int(number) for _, number in OLD_ID.findall(self.libxse.tree.files["include/RE/IDs.h"])]
        missing = [number for number in ids if number and number not in self.bound]
        self.assertEqual((len(missing), ids.count(0)), (383, 11))
        ranges = Counter("OG" if i < 2_000_000 else "NG" if i < 4_000_000 else "1.11.x" for i in missing)
        self.assertEqual(ranges, {"OG": 9, "NG": 366, "1.11.x": 8})

    def test_the_two_entries_the_old_pattern_skips(self):
        missing = [entry for entry in self.entries if entry.id and entry.id not in self.bound]
        self.assertEqual((len(self.entries), len(missing), sum(not entry.id for entry in self.entries)), (1121, 384, 12))
        self.assertIn(2224540, [entry.id for entry in missing])

    def test_types_a_bare_name_hides(self):
        self.assertEqual(len(self.missing), 749)
        self.assertIn("ActorKill::Event", self.missing)
        self.assertNotIn("DETECTION_PRIORITY", self.missing)

    def test_the_documented_id_conflicts_are_found(self):
        found = compare.relocations(self.commonlib)
        names = {entry.name for entry, _ in compare.id_conflicts(self.entries, compare.id_users(self.libxse, self.entries), found, self.bound)}
        documented = {"bhkPickData::GetHitFraction", "MenuCursor::RegisterCursor", "Actor::IsPathing", "BGSSaveLoadFileEntry::DeleteGame", "Actor::GetCollisionFilter"}
        documented |= {"BGSSaveGameBuffer::SaveDataEndian", "SendHUDMessage::PushHUDMode", "SendHUDMessage::PopHUDMode"}
        self.assertLessEqual(documented, names)

    def test_the_documented_signature_differences_are_found(self):
        _, found = compare.signature_differences(self.libxse, self.commonlib, self.entries, compare.relocations(self.commonlib))
        # the analysis's sixth, BSModelDB::Demand, differs only by a type alias
        self.assertLessEqual({2194123, 2222612, 2209001, 2249456, 2207810}, {value for value, _, _ in found})

    def test_sizes_tags_and_tables(self):
        _, sizes = compare.size_differences(self.libxse, self.commonlib)
        self.assertEqual(len(sizes), 14)
        self.assertEqual(compare.tag_differences(self.libxse, self.commonlib, self.pairs)[1], [])
        tables = compare.table_differences(self.libxse.tree, self.commonlib.tree)
        self.assertEqual({kind: len(table["missing"]) for kind, table in tables.items()}, {"RTTI": 936, "VTABLE": 695, "NiRTTI": 0})

    def test_the_fork_point_is_in_both(self):
        for name in ("libxse_commonlibf4", "fo4_commonlib"):
            trees.git(trees.source_path(name), "cat-file", "-e", history.FORK_POINT)


if __name__ == "__main__":
    unittest.main()
