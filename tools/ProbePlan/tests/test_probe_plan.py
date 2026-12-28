"""The probes a change needs, on made-up headers, probes, plans and rows; and that the repo's own plans read back."""

import contextlib
import io
import sys
import unittest
from unittest import mock

from tools.LibxseSync import ledger, trees
from tools.LibxseSync.tests.support import side
from tools.ProbePlan import changes, probe_plan, probes

HEADER = """class A
{
void Play()
{
	using func_t = decltype(&A::Play);
	static REL::Relocation<func_t> func{ REL::RelocationID(55, 2267101) };  // VR: checked
	return func(this);
}
void Stop() { return; }
int size;  // 08
};
inline constexpr CallSite Loop{ REL::VariantID(77, 88, 0x1234) };  // VR: tested
"""
COMMON = """
    void helper() { step(1); }
    struct Row { int id; };
"""
PROBES = """#include "Common.h"
    REBENCH_PROBE("R1", "play", Safety::Mutating, { .needs = { "world" }, .description = "plays (a sound)" }, [](Context& ctx) { a->Play(); });
    REBENCH_PROBE("R1", "stop", Safety::Safe, { .needs = { "world" } }, [](Context& ctx) { RE::A::Stop(); });
    REBENCH_PROBE("R1", "row", Safety::Safe, { .needs = { "world", "exterior" } }, [](Context& ctx) { Row row; });
    REBENCH_PROBE("R1", "load", Safety::Mutating, { .needs = { "world" }, .byName = true }, [](Context& ctx) { helper(); });
    REBENCH_PROBE("R1", "wands", Safety::Safe, { .needs = { "world", "wands" } }, [](Context& ctx) {});
    REBENCH_PROBE("R1", "crash", Safety::Crashy, {}, [](Context& ctx) {});
"""
HAND = 'REBENCH_PROBE("R2", "hand", Safety::Safe, {}, [](Context& ctx) {});'
FILES = {"src/core/probes/Common.h": COMMON, "src/core/probes/R1.cpp": PROBES, "src/vr/probes/R2.cpp": HAND}
PLAN = """
[start]
setup/qasmoke
setup/wands
setup/gun
*
!R1/row                # it wants the outside
[outside]
setup/sanctuary
@exterior
[saves]
setup/qasmoke, setup/bare-hands
R1/load
"""


def row(cl_name: str, *evidence: str, **more: object) -> ledger.Row:
    """
    A ported row with a pass on VR of each probe named.
    """
    return {"kind": "fn", "status": "ported", "name": cl_name, "cl_name": f"RE::{cl_name}", "evidence": [{"by": f"probe {name}", "runtime": "vr", "result": "pass"} for name in evidence], **more}


class Plans(unittest.TestCase):
    def setUp(self):
        self.known = probes.registered(FILES)

    def narrowed(self, *wanted: str) -> str:
        return ", ".join(probes.narrowed(probes.read_plan(PLAN), set(wanted), self.known)[0])

    def test_a_registration_says_what_a_probe_needs(self):
        play, load, hand = (self.known[name] for name in ("R1/play", "R1/load", "R2/hand"))
        self.assertEqual((play.safety, play.needs, play.by_name, play.game), ("Mutating", ("world",), False, ""))
        self.assertEqual((load.by_name, hand.game, self.known["R1/crash"].safety), (True, "vr", "Crashy"))
        self.assertNotIn("sound", play.text)

    def test_a_probe_runs_behind_the_set_up_of_its_section(self):
        self.assertEqual(self.narrowed("R1/play"), "[start], setup/qasmoke, setup/gun, R1/play")
        self.assertEqual(self.narrowed("R1/row"), "[outside], setup/sanctuary, R1/row")
        self.assertEqual(self.narrowed("R1/load", "R1/play"), "[start], setup/qasmoke, setup/gun, R1/play, [saves], setup/qasmoke, setup/bare-hands, R1/load")
        self.assertEqual(self.narrowed("R1/nothing"), "")

    def test_the_wands_are_waited_for_only_when_a_probe_needs_them(self):
        self.assertEqual(self.narrowed("R1/wands", "R1/play"), "[start], setup/qasmoke, setup/wands, setup/gun, R1/wands, R1/play")

    def test_a_slice_is_a_group_only_when_it_takes_no_other_probe(self):
        every = {"R1/play", "R1/stop", "R1/wands"}
        self.assertIn("R1/stop, R1/wands, R1/play", self.narrowed(*every, "R1/row"))
        del self.known["R1/row"]
        self.assertIn("setup/gun, R1/*", self.narrowed(*every))

    def test_what_no_plan_has_is_told(self):
        entries, placed = probes.narrowed(probes.read_plan(PLAN), {"R1/crash", "R1/play"}, self.known)
        self.assertEqual(placed, {"R1/play"})

    def test_the_repos_plans_cut_to_every_probe_have_every_probe(self):
        known = {name: probe for name, probe in probes.registered(trees.read_tree("bench", trees.ROOT, ("src",)).files).items() if not probe.set_up}
        for name in probe_plan.PLANS:
            sections = probes.read_plan((trees.ROOT / "plans" / f"{name}.txt").read_text(encoding="utf-8"))
            entries, placed = probes.narrowed(sections, set(known), known)
            again, same = probes.narrowed(probes.read_plan(", ".join(entries)), set(known), known)
            self.assertEqual((again, same), (entries, placed), name)
            self.assertGreater(len(placed), 10)


class Changes(unittest.TestCase):
    def changed(self, *swaps: tuple[str, str]) -> dict[str, tuple[str, set[str]]]:
        text = HEADER
        for old, new in swaps:
            self.assertIn(old, text)
            text = text.replace(old, new)
        return changes.changed_names(side(CommonLibF4__A=HEADER), side(CommonLibF4__A=text))[0]

    def test_a_marker_or_a_format_is_no_change(self):
        self.assertEqual(self.changed(("VR: checked", "VR: tested"), ("{ return; }", "{\n return;  // why\n}")), {})

    def test_what_changed_has_its_name(self):
        self.assertEqual(set(self.changed(("55, 2267101", "56, 2267101"))), {"A::Play"})
        self.assertEqual(set(self.changed(("0x1234", "0x1235"))), {"Loop"})
        self.assertEqual(set(self.changed(("int size;", "long size;"))), {"A"})
        self.assertEqual(set(self.changed(("Stop()", "Stop(int a_time)"))), {"A::Stop"})

    def test_what_alters_no_call_is_no_change(self):
        play = "bool Hit(Actor* a_target, float a_unk2 = 1.0f) { return func(this, a_target, a_unk2); }"
        for old, new in (
            (play, play.replace("a_unk2", "a_damage").replace("a_target", "a_victim")),
            ("int unk08;  // 08", "int size;  // 08"),
            ("", "enum class Mode { kNone, kAll };\ninline constexpr int COUNT = 3;\nint Undefined(int);"),
        ):
            before, after = (side(A=f"class B\n{{\n{text}\n}};") for text in (old, new))
            self.assertEqual(changes.changed_names(before, after)[0], {}, new)
        # another type of the same name is one, and so is a value of an enum there was
        for old, new, name in ((play, play.replace("float", "int"), "B::Hit"), ("enum class Mode { kNone, kAll };", "enum class Mode { kNone, kAll = 3 };", "B::Mode")):
            before, after = (side(A=f"class B\n{{\n{text}\n}};") for text in (old, new))
            self.assertEqual(set(changes.changed_names(before, after)[0]), {name})

    def test_a_change_counts_on_the_game_that_reads_it(self):
        for old, new, name, games in (
            ("55, 2267101", "56, 2267101", "A::Play", {"vr"}),
            ("55, 2267101", "55, 2267102", "A::Play", {"ae"}),
            ("77, 88, 0x1234", "77, 89, 0x1234", "Loop", {"ae"}),
            ("77, 88, 0x1234", "77, 88, 0x1234, 90", "Loop", {"ae"}),
            ("77, 88, 0x1234", "78, 88, 0x1234", "Loop", set()),
            ("return func(this);", "return func(nullptr);", "A::Play", {"vr", "ae"}),
        ):
            self.assertEqual(self.changed((old, new))[name][1], games, new)

    def test_a_change_outside_any_name_names_its_file(self):
        names, elsewhere = changes.changed_names(side(A=HEADER), side(A=f"#define X 1\n{HEADER}"))
        self.assertEqual((names, elsewhere), ({}, ["A.h"]))

    def bound(self, name: str, *rows: ledger.Row, text: str = "") -> changes.Binding:
        code = {"R1/play": "a->Play();", "R1/stop": "RE::A::Stop();", "R2/hand": ""}
        return changes.bindings({name: (text, {"vr", "ae"})}, list(rows), code, dict.fromkeys(code, ""))[0]

    def test_the_evidence_goes_before_the_code(self):
        self.assertEqual(self.bound("A::Stop", row("A::Stop(int)", "r2/hand")).probes, {"R2/hand": "evidence"})
        self.assertEqual(self.bound("A::Stop", row("A::Stop", "R0/gone")).probes, {"R1/stop": "names it"})
        self.assertEqual(self.bound("A::Play").probes, {"R1/play": changes.METHOD})
        self.assertEqual(self.bound("B::Other").probes, {})

    def test_of_an_overload_only_the_changed_ones_row_counts(self):
        one, two = row("A::Play", "R1/play", ids={"og": 1}), row("A::Play", "R2/hand", ids={"og": 2})
        self.assertEqual(set(self.bound("A::Play", one, two, text="REL::RelocationID(2, 0)").probes), {"R2/hand"})
        self.assertEqual(set(self.bound("A::Play", one, two, text="return 3;").probes), {"R1/play", "R2/hand"})

    def test_a_class_has_the_probes_of_its_members(self):
        self.assertEqual(set(self.bound("A", row("A::size", "R2/hand", kind="layout"), row("A::Play", "R1/play")).probes), {"R2/hand"})

    def test_a_name_that_many_probes_have_is_no_lead(self):
        code = {f"R1/{n}": "RE::A::Stop();" for n in range(changes.LEADS + 1)}
        found = changes.bindings({"A::Stop": ("", {"vr"})}, [], code, dict.fromkeys(code, ""))[0]
        self.assertEqual((found.probes, len(found.many)), ({}, changes.LEADS + 1))
        found = changes.bindings({"A::Stop": ("", {"vr"})}, [], code, dict.fromkeys(code, "") | {"R1/3": "RE::A::Stop();"})[0]
        self.assertEqual((set(found.probes), found.many), ({"R1/3"}, []))

    def probes_changed(self, path: str, old: str, new: str, files: dict[str, str] = FILES) -> tuple[set[str], dict[str, list[str]], list[str]]:
        self.assertIn(old, files[path])
        after = {**files, path: files[path].replace(old, new)}
        found = changes.changed_probes(files, after, probes.registered(files), probes.registered(after))
        return set(found.probes), found.shared, found.unseen

    def test_a_changed_probe_is_found_by_its_own_code_and_what_it_leads_to(self):
        own, common = "src/core/probes/R1.cpp", "src/core/probes/Common.h"
        self.assertEqual(self.probes_changed(own, "Row row;", "Row row{};"), ({"R1/row"}, {}, []))
        self.assertEqual(self.probes_changed(own, "plays (a sound)", "plays"), (set(), {}, [own]))
        self.assertEqual(self.probes_changed(common, "step(1)", "step(2)"), ({"R1/load"}, {}, []))
        self.assertEqual(self.probes_changed(common, "int id;", "long id;"), ({"R1/row"}, {}, []))
        # nobody uses it yet
        self.assertEqual(self.probes_changed(common, "struct Row", "struct Other {};\n    void more() {}\n    struct Row"), (set(), {}, [common]))

    def test_shared_code_that_changed_is_named_once(self):
        own, common = "src/core/probes/R1.cpp", "src/core/probes/Common.h"
        calls = "".join(f'REBENCH_PROBE("R3", "n{n}", Safety::Safe, {{}}, [](Context& ctx) {{ helper(); }});\n' for n in range(changes.LEADS))
        files = {**FILES, own: PROBES + calls}
        names, shared, unseen = self.probes_changed(common, "step(1)", "step(2)", files)
        self.assertEqual((names, list(shared), unseen), (set(), [f"{common}: helper"], []))
        self.assertEqual(len(shared[f"{common}: helper"]), changes.LEADS + 1)
        # a helper of the probe's own file is its own code, however many of its neighbors run it
        files = {**files, own: f"void helper2() {{ step(1); }}\n{files[own].replace('helper()', 'helper2()')}"}
        self.assertEqual(len(self.probes_changed(own, "step(1)", "step(2)", files)[0]), changes.LEADS + 1)

    def test_a_parameters_name_in_a_helper_is_no_change(self):
        common = "src/core/probes/Common.h"
        files = {**FILES, common: COMMON.replace("helper() { step(1); }", "helper(int a_unk = 0) { step(a_unk); }")}
        self.assertEqual(self.probes_changed(common, "a_unk", "a_count", files)[:2], (set(), {}))

    def test_a_headers_code_can_be_in_its_cpp_and_an_include_deeper(self):
        files = {"a/P.cpp": '#include "a/One.h"\nREBENCH_PROBE("R1", "deep", Safety::Safe, {}, [](Context& ctx) { deep(); });', "a/One.h": '#include "a/Two.h"', "a/Two.h": "void deep();", "a/Two.cpp": "void deep() { low(); }"}
        self.assertIn("low()", changes.as_text(changes.reach(changes.joined(files))["R1/deep"]))


class CommandLine(unittest.TestCase):
    def run_main(self, *arguments: str, rows: list[ledger.Row], new: str) -> tuple[int, str]:
        """
        The tool's output for a FO4-CommonLib that went from HEADER to `new`, with the made-up probes and the repo's plans.
        """
        output = io.StringIO()
        output.reconfigure = lambda **_: None
        libraries = {"abcd": side(A=HEADER), None: side(A=new)}
        with contextlib.ExitStack() as stack, contextlib.redirect_stdout(output):
            for patch in (
                mock.patch.object(sys, "argv", ["probe_plan.py", *arguments]),
                mock.patch.object(trees, "read_commonlib", lambda commit: commit),
                mock.patch.object(probe_plan.compare, "load", lambda commit: libraries[commit]),
                mock.patch.object(trees, "read_tree", lambda *_: trees.Tree("bench", "0" * 40, "", False, FILES)),
                mock.patch.object(ledger, "load", lambda: rows),
            ):
                stack.enter_context(patch)
            return probe_plan.main(), output.getvalue()

    def test_each_game_gets_its_own_run_and_what_no_probe_reaches(self):
        code, text = self.run_main("--since", "abcd", rows=[row("A::Play", "R1/play", "R2/hand", ids={"og": 55, "ng": 2, "vr": "id"})], new=HEADER.replace("55, 2267101", "56, 2267102").replace("88, 0x1234", "89, 0x1235"))
        vr, _, ae = text.partition("\nae: ")
        self.assertEqual(code, 1)
        self.assertIn("R2/hand, R1/play", vr)
        self.assertIn("1 probes\n  run safety=mutating probes=", ae)
        self.assertNotIn("R2/hand", ae)
        self.assertIn("no probe reaches 1: Loop", ae)

    def test_a_game_without_the_binding_needs_no_probe(self):
        code, text = self.run_main("--since", "abcd", rows=[row("A::Play", "R1/play", ids={"og": 55, "ng": 0, "vr": "id"})], new=HEADER.replace("55, 22", "56, 22"))
        self.assertEqual((code, "vr: 1 probes" in text, "ae: 0 probes" in text), (0, True, True))

    def test_nothing_to_compare_is_an_error(self):
        with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
            self.run_main(rows=[], new=HEADER)


if __name__ == "__main__":
    unittest.main()
