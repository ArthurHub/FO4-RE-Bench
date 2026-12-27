"""The index of a small made-up source tree."""

import json
import sqlite3
import unittest
from unittest import mock

from tools.DecompIndex import index
from tools.LibxseSync.trees import SourceError

SOURCE = """// @f4 0x140001000 0x20
namespace f4m_140001000 {
// src: PC_PDB_2019
struct Door { void* hinge; int state; };
static_assert(sizeof(Door) == 0x10);
static_assert(offsetof(Door, state) == 0x8);
void Close();
// src: PC_PDB_2019 0x140001000
void Open(Door* door) { Close(); }
}
// @f4 0x140002000 0x10
namespace f4m_140002000 {
struct Door { void* hinge; int state; int extra; };
void FUN_140002000() {}
}
"""
UNITS = {
    "units": [
        {
            "source": "src/a.cpp",
            "functions": [
                {"address": "0x140001000", "symbol": "?Open@f4m_140001000@@YAXPEAUDoor@1@@Z", "size": 32},
                {"address": "0x140002000", "symbol": "?FUN_140002000@f4m_140002000@@YAXXZ", "size": 16},
            ],
            "symbols": {"?Close@f4m_140001000@@YAXXZ": "0x140002000"},
        }
    ]
}
FILES = [("src/a.cpp", SOURCE), ("build/units/1.json", json.dumps(UNITS)), ("include/door.h", "struct Latch { int turned; };\n")]


class SmallTree(unittest.TestCase):
    def setUp(self):
        self.database = sqlite3.connect(":memory:")
        self.addCleanup(self.database.close)
        self.database.executescript(index.SCHEMA)
        patch = mock.patch.object(index, "connect", lambda: self.database)
        patch.start()
        self.addCleanup(patch.stop)

    def test_functions_with_the_origin_of_their_names(self):
        index.fill(self.database, FILES)
        rows = self.database.execute("select address, name, size, line, kind from function order by address").fetchall()
        self.assertEqual(rows, [(0x1000, "Open", 32, 2, "pdb"), (0x2000, "FUN_140002000", 16, 12, "")])

    def test_a_function_without_a_name_has_the_one_its_caller_uses(self):
        index.fill(self.database, FILES)
        self.assertEqual(self.database.execute("select source, target from reference").fetchall(), [(0x1000, 0x2000)])
        self.assertEqual(index.names_of(0x2000), [("Close", "reference", "", 1)])
        self.assertEqual(index.best_name(0x2000), "Close")
        self.assertEqual(index.best_name(0x3000), "")

    def test_every_copy_of_a_class_and_what_is_stated_of_it(self):
        index.fill(self.database, FILES)
        copies = index.by_class("Door")["Door"]
        self.assertEqual([[member.name for member in index.unpack(copy[0])] for copy in copies], [["hinge", "state"], ["hinge", "state", "extra"]])
        self.assertEqual([copy[3] for copy in copies], [0x1000, 0x2000])
        self.assertLess(index.by_class("Latch")["Latch"][0][3], 0)
        self.assertEqual(self.database.execute("select class, member, value from statement").fetchall(), [("Door", "", 0x10), ("Door", "state", 8)])

    def test_a_tree_without_unit_lists_is_an_error(self):
        with self.assertRaises(SourceError):
            index.fill(self.database, FILES[:1])


if __name__ == "__main__":
    unittest.main()
