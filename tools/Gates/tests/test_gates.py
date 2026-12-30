"""That a gate can't pass by anything but its commands' own exit codes and output, with made-up commands in place of the
real ones: no build, no compiler and no exe."""

import contextlib
import io
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.Gates import gates, plans, runner, syntax
from tools.Gates.runner import Gate, Step
from tools.LibxseSync.trees import SourceError

PROJECT = """<Project><ItemDefinitionGroup Condition="'$(Configuration)|$(Platform)'=='Debug|x64'">
<ClCompile>
<AdditionalIncludeDirectories>C:\\bench\\src;C:\\x\\FO4-CommonLib\\CommonLibF4\\include;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>
<AdditionalOptions>%(AdditionalOptions) /Zc:preprocessor /external:I "C:/with space/include" /external:I "C:/x/FO4-CommonLib/CommonLibF4/include"</AdditionalOptions>
<PreprocessorDefinitions>%(PreprocessorDefinitions);WIN32;NAME=&quot;Debug&quot;</PreprocessorDefinitions>
</ClCompile>
<ResourceCompile><PreprocessorDefinitions>OTHER</PreprocessorDefinitions></ResourceCompile>
</ItemDefinitionGroup></Project>"""


def command(code: int = 0, says: str = "") -> list[str]:
    """
    A command that prints a text and exits with a code.
    """
    return [sys.executable, "-c", f"import sys; print({says!r}); sys.exit({code})"]


class Runner(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def step(self, code: int = 0, says: str = "", **more: object) -> Step:
        return Step(command(code, says), self.folder, **more)

    def run_gate(self, *steps: Step, **more: object) -> runner.Result:
        return runner.run_gate(Gate("one", list(steps), **more), self.folder)

    def test_the_exit_code_is_the_commands(self):
        self.assertEqual(self.run_gate(self.step(), self.step()).code, 0)
        self.assertEqual(self.run_gate(self.step(), self.step(3)).code, 3)

    def test_output_that_reads_like_success_doesnt_hide_a_failure(self):
        found = self.run_gate(self.step(7, "PASSED, 100% tests passed, exit 0", expect="PASSED"))
        self.assertEqual(found.code, 7)

    def test_success_without_the_expected_output_is_a_failure(self):
        found = self.run_gate(self.step(0, "No tests were found", expect="100% tests passed"))
        self.assertEqual(found.code, 1)
        self.assertIn("lacks", found.why)

    def test_a_program_that_doesnt_exist_is_a_failure(self):
        found = self.run_gate(Step(["no-such-program-here"], self.folder))
        self.assertEqual(found.code, 127)
        self.assertIn("did not run", found.why)

    def test_a_failure_ends_a_gate_but_for_what_always_runs(self):
        found = self.run_gate(self.step(2, "error: first"), self.step(0, "second"), self.step(0, "put back", always=True))
        log = found.log.read_text(encoding="utf-8")
        self.assertEqual((found.code, found.errors), (2, ["error: first", "put back"]))
        self.assertIn("\nput back", log)
        self.assertNotIn("\nsecond", log)

    def test_a_failure_to_put_back_is_a_failure(self):
        self.assertEqual(self.run_gate(self.step(), self.step(4, always=True)).code, 4)

    def test_what_comes_before_can_fail(self):
        def broken() -> None:
            raise PermissionError("in use")

        self.assertEqual(self.run_gate(self.step(), before=broken).code, 1)

    def test_a_verdict_that_only_counts_comes_with_the_lines_before_it(self):
        text = "> tool check\n| table |\nsome class: no row\nFAILED: 1 problems\n< exit 1\n"
        self.assertEqual(runner.error_lines(text), ["| table |", "some class: no row", "FAILED: 1 problems"])
        many = "".join(f"error {i}\n" for i in range(3))
        self.assertEqual(runner.error_lines(f"{many}done\n"), ["error 0", "error 1", "error 2"])

    def test_a_failed_gate_doesnt_stop_the_others_and_decides_the_whole(self):
        some = [[Gate("bad", [self.step(1)])], [Gate("good", [self.step()]), Gate("too", [self.step()])]]
        with contextlib.redirect_stdout(io.StringIO()):
            results = runner.run_all(some, self.folder / "logs", 2)
        self.assertEqual([(result.name, result.code) for result in results], [("bad", 1), ("good", 0), ("too", 0)])
        self.assertEqual(runner.exit_code(results, 3), 1)
        self.assertIn("FAILED: 2 of 3 gates passed", runner.report(results, 3))
        self.assertEqual(runner.exit_code(results[1:], 2), 0)

    def test_a_gate_without_a_result_is_a_failure(self):
        good = [self.run_gate(self.step())]
        self.assertEqual((runner.exit_code(good, 2), runner.exit_code([], 0)), (1, 1))
        self.assertIn("1 did not run", runner.report(good, 2))


class Plans(unittest.TestCase):
    """
    Every gate the command line can make, its commands replaced one at a time by one that fails.
    """

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        for name in ("a.cpp", "build/REBenchFO4VR.vcxproj", "build-flat/REBenchFO4.vcxproj"):
            (self.folder / name).parent.mkdir(exist_ok=True)
            (self.folder / name).write_text(PROJECT, encoding="utf-8")
        for name in ("build/CMakeFiles/REBenchFO4VR.dir/Debug/cmake_pch.hxx", "build-flat/CMakeFiles/REBenchFO4.dir/Debug/cmake_pch.hxx"):
            (self.folder / name).parent.mkdir(parents=True)
            (self.folder / name).touch()
        (self.folder / "build/vcpkg_installed").mkdir()
        fakes = [(plans, "library", lambda: self.folder), (plans, "git", lambda *_: b"1234567\n"), (plans, "newest_vr_library", lambda: self.folder)]
        fakes += [(plans, "source_path", lambda _: self.folder), (plans.headers, "environment", lambda *_: dict(os.environ))]
        fakes += [(syntax, "library", lambda: self.folder), (syntax, "git", lambda *_: b"1234567\n7654321\n"), (syntax, "compiler", lambda: "cl")]
        fakes += [(syntax, "ROOT", self.folder), (syntax, "CACHE", self.folder)]
        for where, name, value in fakes:
            patch = mock.patch.object(where, name, value)
            patch.start()
            self.addCleanup(patch.stop)
        patch = mock.patch.dict(os.environ, {"VCPKG_ROOT": "vcpkg"})
        patch.start()
        self.addCleanup(patch.stop)

    def plans(self) -> dict[str, list[list[Gate]]]:
        """
        All gates by command.
        """
        return {
            "static": plans.static("HEAD", self.folder),
            "builds": plans.builds(list(plans.LIBRARIES), False, 1),
            "tests": plans.tests(list(plans.SUITES), 1),
            "compile": plans.compiles(list(plans.BENCHES), 1),
            "syntax": syntax.files([str(self.folder / "a.cpp")], list(plans.BENCHES), None),
            "commits": syntax.commits("HEAD", ["vr", "flat"]),
        }

    def test_each_gate_fails_when_any_of_its_commands_does(self):
        def run(arguments: list[str], stdout: io.BufferedWriter, **_: object) -> mock.Mock:
            stdout.write(arguments[1].encode())
            stdout.flush()
            return mock.Mock(returncode=int(arguments[0]))

        said = {r"100% tests passed": "100% tests passed", r"(?m)^Ran [1-9]\d* tests?": "Ran 9 tests", "PASSED": "PASSED"}
        for kind, groups in self.plans().items():
            for gate in (gate for group in groups for gate in group):
                for broken in range(-1, len(gate.steps)):
                    steps = [Step(["5" if i == broken else "0", said.get(step.expect, "")], self.folder, None, step.expect, step.always) for i, step in enumerate(gate.steps)]
                    with self.subTest(kind=kind, gate=gate.name, broken=broken), mock.patch.object(runner.subprocess, "run", run):
                        self.assertEqual(runner.run_gate(Gate(gate.name, steps), self.folder).code, 0 if broken < 0 else 5)

    def test_the_static_gates(self):
        groups = plans.static("HEAD", self.folder)
        self.assertEqual({gate.name for group in groups for gate in group}, set(plans.STATIC))
        self.assertEqual([gate.name for gate in groups[0]], ["layout"], "the layout check fills the cache the others read")

    def test_the_builds_go_one_after_another(self):
        self.assertEqual([len(group) for group in plans.builds(["vr", "flat", "all"], False, 1)], [1, 1, 1])
        self.assertNotIn("VCPKG_ROOT", plans.library_environment(1))

    def test_githubs_compiler_has_a_folder_of_its_own(self):
        ((newest,), (github,)) = plans.builds(["vr", "vr-github"], False, 1)
        folder = github.steps[0].command[github.steps[0].command.index("-B") + 1]
        self.assertTrue(folder.endswith("vr-github"))
        self.assertNotIn(folder, " ".join(step.text() for step in newest.steps))

    def test_the_frameworks_tests_are_switched_off_again(self):
        ((gate,),) = plans.tests(["bench-vr"], 1)
        self.assertIn("-DF4CF_BUILD_TESTS=OFF", gate.steps[-1].command)
        self.assertTrue(gate.steps[-1].always)

    def test_a_projects_options(self):
        options = syntax.project_options(PROJECT, Path("D:/mine"))
        self.assertIn("/Zc:preprocessor", options)
        self.assertIn('/DNAME="Debug"', options)
        self.assertNotIn("/DOTHER", options)
        self.assertEqual(options[options.index("/external:I") + 1], "C:/with space/include")
        self.assertEqual([str(Path("D:/mine")) in option for option in options].count(True), 2)
        with self.assertRaises(SourceError):
            syntax.project_options(PROJECT.replace("FO4-CommonLib", "Other"), Path("D:/mine"))

    def test_a_missing_file_is_an_error(self):
        with self.assertRaises(SourceError):
            syntax.files(["no-such-file.cpp"], ["vr"], None)


class CommandLine(unittest.TestCase):
    def main(self, *arguments: str) -> tuple[int, str]:
        """
        The exit code and output of the command line.
        """
        output = io.TextIOWrapper(io.BytesIO(), encoding="utf-8")
        with mock.patch.object(sys, "argv", ["gates.py", *arguments]), contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            code = gates.main()
        output.seek(0)
        return code, output.read()

    def test_the_exit_code(self):
        with tempfile.TemporaryDirectory() as name, mock.patch.object(plans, "CACHE", Path(name)):
            for code, wanted in ((0, 0), (9, 1)):
                with mock.patch.object(gates, "make", lambda *_, code=code: [[Gate("x", [Step(command(code), Path(name))])]]):
                    self.assertEqual(self.main("tests", "tools")[0], wanted)
            with mock.patch.object(gates, "make", lambda *_: [[]]):
                self.assertEqual(self.main("tests", "tools")[0], 2)

    def test_an_input_that_is_missing(self):
        code, text = self.main("syntax", "no-such-file.cpp")
        self.assertEqual(code, 2)
        self.assertIn("error: no file", text)


if __name__ == "__main__":
    unittest.main()
