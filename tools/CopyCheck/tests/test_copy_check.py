"""The search for shared runs, on made-up files."""

import contextlib
import io
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.CopyCheck import copy_check

LEAST = {"words": 6, "code": 14}
SENTENCE = "The solver keeps one manifold for each pair of bodies in contact."
SOURCE = f"// {SENTENCE}\nint add(int a, int b)\n{{\n\treturn a + b;\n}}\n"


class Shared(unittest.TestCase):
    def runs(self, text: str, name: str = "mine.h") -> list[tuple[str, int, str]]:
        return [(run.kind, run.length, run.text) for run in copy_check.shared({name: text}, iter([("theirs.h", SOURCE)]), LEAST)]

    def test_a_copied_sentence_is_found_whole(self):
        found = self.runs("// Here: the solver keeps one manifold for\n// each pair of bodies, always.\nint x;\n")
        self.assertEqual(found, [("words", 10, "the solver keeps one manifold for each pair of bodies")])

    def test_five_words_are_too_few(self):
        self.assertEqual(self.runs("// the solver keeps one manifold per pair\n"), [])

    def test_copied_code_is_found_whatever_its_layout(self):
        found = self.runs("int add( int a, int b ) { return a + b; }\n")
        self.assertEqual([(kind, length) for kind, length, _ in found], [("code", 16)])

    def test_a_comments_words_arent_code_nor_the_other_way_around(self):
        self.assertEqual(self.runs(f'const char* text = "{SENTENCE}";\n'), [])

    def test_a_line_of_a_block_comment_whose_start_isnt_there(self):
        self.assertEqual([kind for kind, *_ in self.runs(f" * {SENTENCE}\n")], ["words"])

    def test_a_document_is_words_as_a_whole(self):
        self.assertEqual([kind for kind, *_ in self.runs(SENTENCE, "notes.md")], ["words"])

    def test_offsets_that_count_up_arent_a_run(self):
        self.assertEqual(copy_check.shared({"a.h": "// 10 11 12 13 14 15 16"}, iter([("b.h", "// 10 11 12 13 14 15 16")]), LEAST), [])


class CommandLine(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        (self.folder / "sdk").mkdir()
        (self.folder / "sdk/theirs.h").write_text(SOURCE, encoding="utf-8")

    def run_main(self, *arguments: str) -> tuple[int, str]:
        output = io.StringIO()
        output.reconfigure = lambda **_: None
        with mock.patch.object(sys, "argv", ["copy_check.py", *arguments]), contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            return copy_check.main(), output.getvalue()

    def test_the_exit_code(self):
        copied, own = self.folder / "copied.h", self.folder / "own.h"
        copied.write_text(SOURCE, encoding="utf-8")
        own.write_text("// one manifold per pair\n", encoding="utf-8")
        self.assertEqual(self.run_main(str(self.folder / "sdk"), "--file", str(copied))[0], 1)
        self.assertEqual(self.run_main(str(self.folder / "sdk"), "--file", str(own))[0], 0)

    def test_nothing_to_compare_with_is_an_error(self):
        (self.folder / "empty").mkdir()
        file = self.folder / "sdk/theirs.h"
        for source in ("empty", "nowhere"):
            self.assertEqual(self.run_main(str(self.folder / source), "--file", str(file))[0], 2)
        self.assertEqual(self.run_main(str(self.folder / "sdk"), "--file", str(self.folder / "nothing.h"))[0], 2)

    def test_what_a_repo_gained(self):
        repo = self.folder / "repo"
        repo.mkdir()

        def git(*arguments: str) -> None:
            subprocess.run(["git", "-C", str(repo), "-c", "user.name=t", "-c", "user.email=t@example.com", "-c", "commit.gpgsign=false", *arguments], check=True, capture_output=True)

        git("init", "-q")
        (repo / "a.h").write_text("// old\n", encoding="utf-8")
        git("add", ".")
        git("commit", "-q", "-m", "one")
        (repo / "a.h").write_text("// old\n// new\n", encoding="utf-8")
        (repo / "b.h").write_text("// never added\n", encoding="utf-8")
        self.assertEqual(copy_check.added(repo, "HEAD", "."), {"a.h": "// new", "b.h": "// never added\n"})
        with self.assertRaises(copy_check.SourceError):
            copy_check.added(repo, "nosuchcommit", ".")


if __name__ == "__main__":
    unittest.main()
