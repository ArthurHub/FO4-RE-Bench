"""The counts of FO4-CommonLib's release 2.0.0. Skipped without the inputs; it takes a few seconds."""

import unittest

from tools.LibraryStats import count, library_stats
from tools.LibxseSync.trees import SourceError, read_commonlib

COMMIT = "1249f7ac"


class Baseline(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            cls.counts = count.count(read_commonlib(COMMIT), library_stats.read_ids())
        except SourceError as error:
            raise unittest.SkipTest(str(error))

    def test_the_functions(self):
        found = self.counts.functions
        self.assertEqual([found[name] for name in ("total", *count.GAMES)], [834, 828, 820, 663, 663])
        self.assertEqual([self.counts.marks[mark] for mark in (*count.MARKS, "")], [0, 76, 75, 6, 677])

    def test_the_rest(self):
        found = self.counts
        self.assertEqual((found.data["total"], found.events, found.classes, found.sized, found.sites), (110, 23, 1436, 1324, 23))
        # casts and templates, whose address is stated elsewhere
        self.assertEqual({name.rpartition("/")[2].partition(":")[0] for name in found.unread}, {"BSGeometry.h", "NiRTTI.h", "RTTI.h"})


if __name__ == "__main__":
    unittest.main()
