"""How a layout dump is read."""

import unittest

from tools.VRLayoutCheck import headers
from tools.VRLayoutCheck.tests.support import DUMP


class Parsing(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.found = headers.parse(DUMP.replace("\n", "\r\n"))

    def test_only_the_librarys_classes(self):
        self.assertEqual(sorted(self.found), ["Base", "Menu"])

    def test_members_with_their_sizes_and_owners(self):
        members = [(member.offset, member.size, member.name, member.owner) for member in self.found["Menu"].members]
        self.assertEqual(
            members,
            [
                (0, 8, "{vfptr}", "Base"),
                (8, 4, "refCount", "Base"),
                (12, 4, "", "Base"),
                (16, 8, "{vfptr}", "Sink<Event>"),
                (24, 16, "local", "Menu"),
                (40, 1, "open", "Menu"),
                (40, 1, "shown", "Menu"),
                (41, 3, "", "Menu"),
                (44, 4, "depth", "Menu"),
            ],
        )
        self.assertEqual([member.name for member in self.found["Menu"].members if member.bits], ["open", "shown"])
        self.assertEqual(self.found["Menu"].at(30).name, "local")

    def test_bases_and_vtables(self):
        self.assertEqual(self.found["Menu"].bases, [("Base", 0), ("Sink<Event>", 16)])
        self.assertEqual(self.found["Menu"].tables, {0: {0: "Menu::{dtor}", 1: "Menu::Update"}, 16: {0: "Menu::{dtor}"}})


if __name__ == "__main__":
    unittest.main()
