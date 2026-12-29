"""The close of a round on made-up rows, headers, results and probes: nothing of the repo's own is read or written."""

import contextlib
import copy
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.LibxseSync import ledger, trees
from tools.LibxseSync.tests.support import side
from tools.RoundClose import close, credit, round_close, rows
from tools.RoundClose.rows import Outcome

HEADER = """class A
{
void Play()
{
	using func_t = decltype(&A::Play);
	static REL::Relocation<func_t> func{ REL::RelocationID(55, 2267101) };  // VR: checked
	return func(this);
}
void Stop()
{
	using func_t = decltype(&A::Stop);
	static REL::Relocation<func_t> func{ REL::RelocationID(56, 2267102) };  // VR: broken (why)
	return func(this);
}
};
"""
DRAFT = {
    "name": "A::Play",
    "kind": "fn",
    "status": "ported",
    "cl_name": "RE::A::Play",
    "ids": {"og": 55, "ng": 2267101, "vr": "id", "ae": 2267101},
    "exe": "Starts the sound.",
    "probes": ["R1/sound"],
}
PENDING = {"source": "libxse", "kind": "fn", "name": "A::Play", "libxse_id": 2267101, "slice": "R1", "status": "pending", "note": "later"}
PROBES = """
    bool heard(RE::A* a)
    {
        a->Play();
        return RE::A::IsOn();
    }
    Step sound(Context& ctx)
    {
        return heard(nullptr) ? Step::pass("ok") : Step::fail("no");
    }
    REBENCH_PROBE("R1", "sound", Safety::Safe, { .description = "calls A::Unused" }, sound);
    REBENCH_PROBE("R1", "other", Safety::Safe, {}, [](Context& ctx) { return Step::pass("ok"); });
"""

# how the probes of rounds 24, 30 and 32 stand in their files, which had them credited with their neighbors' calls
NEIGHBORS = """
namespace bench::forms
{
    constexpr std::array<Writer, 1> WRITERS{ { { "ExtraKeywords::SaveGame", 1 } } };
    void cell(Tally& a_tally) { a_tally.that(own->GetFirstRefr() == first, "TESObjectCELL::GetFirstRefr"); }
    void npcs(Tally& a_tally) { a_tally.that(npc->GetUniqueActor() == actor, "TESNPC::GetUniqueActor"); }
    void water(Tally& a_tally) { a_tally.that(tes->GetWaterHeight(here) == 1, "TES::GetWaterHeight"); }
    Step forms(Context& ctx) { npcs(tally); return tally.end(ctx); }
    Step places(Context& ctx) { const auto& npcs = list.npcs; for (auto* forms : RE::TESDataHandler::forms) { use(forms, npcs); } cell(tally); water(tally); return tally.end(ctx); }
    Step nearby(Context& ctx) { auto* cell = player().parentCell; return look(cell) ? Step::pass("ok") : Step::fail("no"); }
    Step saves(Context& ctx) { return watch(WRITERS[0]); }
    REBENCH_PROBE("R1", "forms", Safety::Safe, {}, forms);
    REBENCH_PROBE("R1", "places", Safety::Safe, {}, places);
    Step managers(Context& ctx) { return RE::PlayerRegionState::GetSingleton() ? Step::pass("ok") : Step::fail("no"); }
    REBENCH_PROBE("R1", "nearby", Safety::Safe, {}, nearby);
    REBENCH_PROBE("R1", "managers", Safety::Safe, {}, [](Context& ctx) -> Step { return managers(ctx); });
    REBENCH_PROBE("R1", "saves", Safety::Safe, {}, saves);
}
namespace bench::doors
{
    void cell(Tally& a_tally) { door->CanActorUnlock(actor); }
    Step doors(Context& ctx) { if (first) { auto* cell = here(); } cell(tally); return Step::pass("ok"); }
    REBENCH_PROBE("R2", "doors", Safety::Safe, {}, doors);
}
"""


def outcomes(**statuses: str) -> rows.Results:
    """
    Results with the probe R1/sound at a status on each exe named, and none on the others.
    """
    return {exe: {"R1/sound": Outcome(statuses[exe], "2026-01-02T03:04:05Z", "said", {})} if exe in statuses else {} for exe in rows.FILES}


class Close(unittest.TestCase):
    def setUp(self):
        self.side = side(CommonLibF4__A=HEADER)

    def close(self, draft: dict, results: rows.Results, row: dict = PENDING, **more: object) -> tuple[ledger.Row, close.Plan]:
        found = [copy.deepcopy(row)]
        plan = close.close([draft], found, self.side, results, "abcd1234", **more)
        return found[-1], plan

    def test_a_row_gets_its_proof_and_the_headers_marker(self):
        row, plan = self.close(DRAFT, outcomes(vr="passed", ae="passed"))
        self.assertEqual((plan.problems, row["status"], row["marker"], "note" in row), ([], "ported", "checked", False))
        self.assertEqual([item["by"] for item in row["evidence"]], ["exe", "probe R1/sound", "probe R1/sound"])
        self.assertEqual(row["evidence"][2], {"by": "probe R1/sound", "runtime": "1.11.240", "date": "2026-01-02", "commit": "abcd1234", "result": "pass"})

    def test_a_tested_row_needs_a_word_for_its_proof(self):
        self.side = side(CommonLibF4__A=HEADER.replace("VR: checked", "VR: tested"))
        self.assertEqual(self.close(DRAFT, outcomes(vr="passed"))[1].problems, ["fn A::Play: tested without proof"])
        row, plan = self.close({**DRAFT, "proof": "effect"}, outcomes(vr="passed"))
        self.assertEqual((plan.problems, row["proof"]), ([], {"kind": "effect", "by": "R1/sound"}))
        # what a row says stays when a later round closes it again without a word
        again, plan = self.close(DRAFT, outcomes(vr="passed"), row=row)
        self.assertEqual((plan.problems, again["proof"]), ([], row["proof"]))

    def test_a_weak_word_isnt_enough_and_doesnt_replace_a_better_one(self):
        self.side = side(CommonLibF4__A=HEADER.replace("VR: checked", "VR: tested"))
        good = {"kind": "effect", "by": "R1/sound"}
        for word in ledger.WEAK:
            weak = {"kind": word, "gap": "the answer"} if word == "result" else word
            self.assertIn(f"tested with proof {word}", self.close({**DRAFT, "proof": weak}, outcomes(vr="passed"))[1].problems[0])
            row, plan = self.close({**DRAFT, "proof": weak}, outcomes(vr="passed"), row={**PENDING, "marker": "tested", "proof": good})
            self.assertEqual((plan.problems, row["proof"]), ([], good))
        # a better word takes the place of a weak one
        row, plan = self.close({**DRAFT, "proof": "effect"}, outcomes(vr="passed"), row={**PENDING, "proof": {"kind": "none"}})
        self.assertEqual((plan.problems, row["proof"]), ([], good))

    def test_a_reading_gets_the_hash_of_what_the_header_says(self):
        self.side = side(CommonLibF4__A=HEADER.replace("VR: checked", "VR: verified"))
        reading = {"result": "agrees", "date": "2026-01-02", "by": "a blind reader", "read": ["vr"]}
        row, plan = self.close({**DRAFT, "proof": "effect", "reading": reading}, outcomes(vr="passed"))
        self.assertEqual((plan.problems, row["marker"], len(row["reading"]["declared"])), ([], "verified", 16))
        self.assertEqual(self.close({**DRAFT, "proof": "effect"}, outcomes(vr="passed"))[1].problems, ["fn A::Play: verified without a reading"])
        self.assertIn("verified with proof ran", self.close({**DRAFT, "proof": "ran", "reading": reading}, outcomes(vr="passed"))[1].problems[0])

    def test_closing_twice_changes_nothing(self):
        once, _ = self.close(DRAFT, outcomes(vr="passed"))
        twice, plan = self.close(DRAFT, outcomes(vr="passed"), row=once)
        self.assertEqual((twice, plan.done, plan.problems), (once, [], []))

    def test_a_game_the_row_has_no_id_for_gets_no_evidence(self):
        ids = {"og": None, "ng": None, "vr": "0x10", "ae": None}
        plain = {name: value for name, value in DRAFT.items() if name != "ids"}
        for draft in ({**DRAFT, "ids": ids, "cl_name": "RE::A::Own"}, {**plain, "cl_name": "RE::A::Own", "by": {"vr": ["R1/sound"], "ae": ["R1/sound"]}}):
            row, plan = self.close({**draft, "marker": "checked"}, outcomes(vr="passed", ae="passed"), row={**PENDING, "ids": ids})
            self.assertEqual((plan.problems, [item.get("runtime") for item in row["evidence"]]), ([], [None, "vr"]))
        self.assertIn("no evidence on ae from R1/sound", plan.notes[0])

    def test_a_port_no_probe_passed_for_is_a_problem(self):
        _, plan = self.close(DRAFT, outcomes(vr="failed"))
        self.assertIn("ported, but none of its probes passed", plan.problems[0])
        _, plan = self.close(DRAFT, outcomes())
        self.assertIn("R1/sound has no result on any exe", plan.problems[0])

    def test_a_row_that_isnt_there_or_is_closed_is_a_problem(self):
        self.assertIn("no such row", self.close({**DRAFT, "name": "A::Pley"}, outcomes(vr="passed"))[1].problems[0])
        closed, _ = self.close(DRAFT, outcomes(vr="passed"))
        self.assertIn("is ported, the draft says pending", self.close({**DRAFT, "status": "pending"}, outcomes(), row=closed)[1].problems[0])

    def test_no_ids_dont_replace_the_rows(self):
        draft = {**DRAFT, "ids": dict.fromkeys(("og", "ng", "vr", "ae"))}
        self.assertEqual(self.close(draft, outcomes(vr="passed"), row={**PENDING, "ids": DRAFT["ids"]})[0]["ids"], DRAFT["ids"])

    def test_a_fix_names_the_layout_check_only_when_it_ran(self):
        draft = {"name": "A: size", "kind": "fix", "status": "ported", "new": True, "source": "re", "slice": "R1", "cl_name": "RE::A", "exe": "0x10 bytes.", "note": "it was 0x8"}
        for checked in (False, True):
            row, plan = self.close(draft, outcomes(), layout_checked=checked)
            self.assertEqual((plan.problems, "VRLayoutCheck" in [item["by"] for item in row["evidence"]]), ([], checked))
        self.assertEqual(row["note"], "FO4-CommonLib's own error: it was 0x8")


class Mark(unittest.TestCase):
    def mark(self, *drafts: dict, **statuses: str) -> tuple[str, close.Plan]:
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / "CommonLibF4").mkdir()
            (Path(folder) / "CommonLibF4/A.h").write_text(HEADER, encoding="utf-8", newline="")
            files, plan = close.mark(list(drafts), side(CommonLibF4__A=HEADER), Path(folder), outcomes(**statuses))
            self.assertEqual((Path(folder) / "CommonLibF4/A.h").read_text(encoding="utf-8"), HEADER)
            return b"".join(files.values()).decode(), plan

    def test_only_a_pass_on_vr_marks(self):
        draft = {**DRAFT, "proof": "effect"}
        self.assertEqual(self.mark(draft, vr="passed")[0], HEADER.replace("VR: checked", "VR: tested"))
        self.assertEqual(self.mark(draft, vr="failed", ae="passed")[0], "")

    def test_a_probe_that_didnt_see_what_it_does_doesnt_mark(self):
        for word in ("watched", "ran", "none", {"kind": "result", "by": "R1/sound", "gap": "the answer"}):
            text, plan = self.mark({**DRAFT, "proof": word}, vr="passed")
            self.assertEqual((text, plan.problems, len(plan.notes)), ("", [], 1))
        self.assertIn("no word for its proof", self.mark(DRAFT, vr="passed")[1].problems[0])

    def test_a_reading_that_agrees_marks_what_was_seen_as_verified(self):
        reading = {"result": "agrees", "date": "2026-01-02", "by": "a blind reader", "read": ["vr"]}
        self.assertEqual(self.mark({**DRAFT, "proof": "effect", "reading": reading}, vr="passed")[0], HEADER.replace("VR: checked", "VR: verified"))
        self.assertEqual(self.mark({**DRAFT, "proof": "effect", "reading": reading | {"result": "wrong"}}, vr="passed")[0], HEADER.replace("VR: checked", "VR: tested"))
        # nobody saw it work: the reading alone marks nothing
        text, plan = self.mark({**DRAFT, "proof": "ran", "reading": reading}, vr="passed")
        self.assertEqual((text, plan.problems, len(plan.notes)), ("", [], 2))

    def test_a_hook_site_is_marked_behind_its_functions_name_once_its_place_is_shown(self):
        text = """namespace HookSites
{
	inline constexpr CallSite Horn{
		REL::VariantID(55, 2267101, 0x1230),  // A::Play, VR: checked
		REL::VariantOffset(0x1, 0x2, 0x3)
	};
}
"""
        draft = {**DRAFT, "name": "HookSites::Horn", "kind": "hook-site", "cl_name": "RE::HookSites::Horn", "ids": {"og": 55, "ng": 2267101, "vr": "0x1230"}}
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / "CommonLibF4").mkdir()
            (Path(folder) / "CommonLibF4/A.h").write_text(text, encoding="utf-8", newline="")
            for proof, marked in ((None, False), ("site", False), ({"place": "aligned"}, True), ("effect", True)):
                files, plan = close.mark([{**draft, "proof": proof}], side(CommonLibF4__A=text), Path(folder), outcomes(vr="passed"))
                self.assertEqual((plan.problems, len(plan.notes)), ([], 0 if marked else 1))
                self.assertEqual(b"".join(files.values()).decode(), text.replace("VR: checked", "VR: tested") if marked else "")

    def test_another_marker_stays(self):
        self.assertEqual(self.mark({**DRAFT, "cl_name": "RE::A::Stop", "ids": {"og": 56}}, vr="passed")[0], "")

    def test_a_function_without_its_marker_is_a_problem(self):
        self.assertIn("no `// VR:` marker by RE::A::Play", self.mark({**DRAFT, "ids": {"og": 57}}, vr="passed")[1].problems[0])


class Credit(unittest.TestCase):
    def setUp(self):
        self.code = credit.probe_code({"R1_a.cpp": PROBES})

    def by_exe(self, row: dict, results: rows.Results) -> dict[str, list[str]]:
        return credit.by_exe(row, credit.credit(row, self.code, results), results)

    def test_a_call_counts_through_the_files_functions_and_a_text_doesnt(self):
        self.assertEqual(credit.credit({"name": "A::IsOn"}, self.code, outcomes()).calls, ["R1/sound"])
        self.assertEqual(credit.credit({"name": "A::Unused"}, self.code, outcomes()).calls, [])

    def judging(self, name: str) -> list[str]:
        """
        The probes of NEIGHBORS that judge a function which a draft claims all of them for.
        """
        code = credit.probe_code({"R1_forms.cpp": NEIGHBORS})
        return credit.credit({"name": name, "probes": list(code)}, code, outcomes()).calls

    def test_a_probe_isnt_credited_with_its_neighbors_calls(self):
        self.assertEqual(self.judging("TESNPC::GetUniqueActor"), ["R1/forms"])
        # the function that stands behind a probe's registration is the next one's
        self.assertEqual(self.judging("PlayerRegionState::GetSingleton"), ["R1/managers"])
        # a variable named as another probe's helper is no call of it
        self.assertEqual(self.judging("TESObjectCELL::GetFirstRefr"), ["R1/places"])

    def test_a_probe_reaches_its_own_namespaces_helper_and_a_table(self):
        self.assertEqual(self.judging("TESObjectDOOR::CanActorUnlock"), ["R2/doors"])
        self.assertEqual(self.judging("ExtraKeywords::SaveGame"), ["R1/saves"])

    def test_a_function_missing_from_a_count_by_function_wasnt_judged(self):
        code = credit.probe_code({"R1_forms.cpp": NEIGHBORS})
        results = {**outcomes(), "vr": {"R1/places": Outcome("passed", "2026-01-02T03:04:05Z", "2 members", {"TESObjectCELL::GetFirstRefr": "195 ok", "UI::GetSingleton": "1 ok"})}}
        for name, probes in (("TESObjectCELL::GetFirstRefr", ["R1/places"]), ("TES::GetWaterHeight", [])):
            row = {"name": name, "probes": ["R1/places"]}
            self.assertEqual(credit.by_exe(row, credit.credit(row, code, results), results)["vr"], probes)

    def test_what_the_message_leaves_out_wasnt_judged_whatever_the_notes_count(self):
        row = {"name": "A::IsOn", "probes": ["R1/sound"]}
        messages = [
            ("2 bindings judged", ["R1/sound"]),
            ("2 bindings judged; not judged: B::IsOn (no scene; none found)", ["R1/sound"]),
            ("1 bindings judged; not judged: B::Play (no A::IsOn)", ["R1/sound"]),
            ("1 bindings judged; not judged: B::Play (no scene); not judged: A::IsOn (only one answer)", []),
            ("3 functions did what they say; not judged: B::Play, A::IsOn", []),
        ]
        for message, probes in messages:
            for note in ("1 ok", "4 calls, 4 ok"):
                results = outcomes(vr="passed", ae="passed")
                results["vr"]["R1/sound"].notes["A::IsOn"] = note
                results["vr"]["R1/sound"].message = message
                found = self.by_exe(row, results)
                self.assertEqual((found["vr"], found["ae"]), (probes, ["R1/sound"]), message)

    def test_a_method_of_that_name_counts_only_when_the_draft_claims_the_probe(self):
        found = credit.credit({"name": "A::Play"}, self.code, outcomes())
        self.assertEqual((found.calls, found.maybe), ([], ["R1/sound"]))
        self.assertEqual(credit.credit({"name": "A::Play", "probes": ["r1/sound"]}, self.code, outcomes()).calls, ["R1/sound"])

    def test_what_a_watching_probe_saw_is_by_exe(self):
        results = outcomes(vr="passed", ae="passed")
        results["vr"]["R1/sound"].notes["A::Seen"] = "3 calls, all right"
        results["ae"]["R1/sound"].notes["A::Seen"] = "0 calls"
        found = self.by_exe({"name": "A::Seen"}, results)
        self.assertEqual((found["vr"], found["ae"]), (["R1/sound"], []))

    def test_a_count_judges_a_call_operator_the_code_doesnt_name(self):
        results = outcomes(vr="passed", ae="passed")
        results["vr"]["R1/sound"].notes["A::Reset::operator()"] = "2 ok"
        results["ae"]["R1/sound"].notes["A::Reset::operator()"] = "0 ok, not judged: only one answer in 1 cases (0 yes, 1 no)"
        row = {"name": "A::Reset::operator() (kReset)", "probes": ["R1/sound"]}
        found = self.by_exe(row, results)
        self.assertEqual((found["vr"], found["ae"]), (["R1/sound"], []))
        # a probe the draft doesn't claim is no judge by its notes alone
        self.assertEqual(self.by_exe({"name": row["name"]}, results)["vr"], [])

    def test_a_failed_probe_isnt_credited(self):
        results = outcomes(vr="failed")
        self.assertEqual(self.by_exe({"name": "A::IsOn"}, results)["vr"], [])

    def test_a_game_without_the_function_isnt_credited(self):
        results = outcomes(vr="passed", og="passed", ng="passed", ae="passed")
        on = {"kind": "fn", "status": "ported", "name": "A::IsOn"}
        cases = [
            ({"og": None, "ng": None, "vr": "0x10", "ae": None}, {"vr"}),
            ({"og": 1, "ng": 2, "vr": None, "ae": None}, {"og", "ng", "ae"}),
            ({"og": 1, "ng": 0, "vr": "id"}, {"og", "vr"}),
            # what a row doesn't name it doesn't deny
            ({"og": 1, "ng": 2}, {"og", "ng", "ae", "vr"}),
            ({}, {"og", "ng", "ae", "vr"}),
        ]
        for ids, has in cases:
            self.assertEqual({exe for exe, some in self.by_exe({**on, "ids": ids}, results).items() if some}, has, ids)
            self.assertEqual({exe for exe in results if rows.judges({**on, "ids": ids, "probes": ["R1/sound"]}, exe)}, has, ids)

    def test_a_hook_that_isnt_on_this_game_saw_nothing(self):
        results = outcomes(vr="passed", ae="passed")
        results["vr"]["R1/sound"].notes["A::Seen"] = "no hook: not on this runtime"
        results["ae"]["R1/sound"].notes["A::Seen"] = "3 calls"
        found = self.by_exe({"name": "A::Seen", "probes": ["R1/sound"]}, results)
        self.assertEqual((found["vr"], found["ae"]), ([], ["R1/sound"]))


class CreditClass(unittest.TestCase):
    def by(self, vr: dict, ae: dict, code: str = "", **more: object) -> set[str]:
        """
        The exes R1/sound is credited on for RE::N::Box, from the notes of its runs on VR and 1.11.240.
        """
        results = outcomes(vr="passed", ae="passed")
        results["vr"]["R1/sound"].notes.update(vr)
        results["ae"]["R1/sound"].notes.update(ae)
        row = {"kind": "type", "status": "ported", "name": "N::Box", "cl_name": "RE::N::Box", "probes": ["r1/sound"], **more}
        found = credit.credit_class(row, {"R1/sound": code}, results)
        self.assertEqual({name for some in found.values() for name in some} - {"R1/sound"}, set())
        return {exe for exe, some in found.items() if some}

    def test_only_a_game_whose_run_met_the_class_counts(self):
        self.assertEqual(self.by({"N::Box": "0x18 x4"}, {"N::Box": "0x18 x1"}), {"vr", "ae"})
        self.assertEqual(self.by({}, {"N::Box": "0x18 x4"}, code="Box"), {"ae"})
        for unmet in ("0 ok", "none met", "not known: 0x18 x3", "0x20 x3 WRONG", "absent here"):
            self.assertEqual(self.by({"Box": "3 ok"}, {"Box": unmet}), {"vr"}, unmet)

    def test_a_note_can_name_a_member(self):
        self.assertEqual(self.by({"Box::size": "12 ok", "Box::name": "not judged"}, {"Box::size": "0 ok"}), {"vr"})
        self.assertEqual(self.by({"Boxes": "3 ok", "Other::BoxOf": "3 ok"}, {}), set())

    def test_a_probe_that_notes_no_class_counts_by_its_code_or_the_drafts_word(self):
        self.assertEqual(self.by({}, {}, code="RE::VTABLE::N__Box"), {"vr", "ae"})
        self.assertEqual(self.by({}, {}, code="Boxes"), set())
        self.assertEqual(self.by({}, {}, by={"vr": ["R1/sound"]}), {"vr"})
        # a later run that met the class counts where an earlier `credit` left the game out
        self.assertEqual(self.by({"Box": "1 ok"}, {"Box": "2 ok"}, by={"vr": ["R1/sound"], "ae": []}), {"vr", "ae"})


class CommandLine(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.drafts, self.ledger = self.folder / "rows.json", self.folder / "ledger.jsonl"
        self.drafts.write_text(json.dumps([DRAFT]), encoding="utf-8")
        ledger.save([copy.deepcopy(PENDING)], self.ledger)

    def run_main(self, *arguments: str, results: rows.Results) -> tuple[int, str]:
        library = side(CommonLibF4__A=HEADER)
        output, load, save = io.StringIO(), ledger.load, ledger.save
        output.reconfigure = lambda **_: None
        patches = [
            mock.patch.object(sys, "argv", ["round_close.py", *arguments]),
            mock.patch.object(rows, "read_results", lambda since="", others=None: results),
            mock.patch.object(round_close.compare, "load", lambda _: library),
            mock.patch.object(trees, "read_commonlib", lambda: None),
            mock.patch.object(trees, "source_path", lambda _: self.folder),
            mock.patch.object(trees, "git", lambda *_: b"abcd1234\n"),
            mock.patch.object(ledger, "load", lambda: load(self.ledger)),
            mock.patch.object(ledger, "save", lambda some: save(some, self.ledger)),
        ]
        with contextlib.ExitStack() as stack, contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            for patch in patches:
                stack.enter_context(patch)
            return round_close.main(), output.getvalue()

    def test_a_claim_the_watching_probe_denies_doesnt_mark(self):
        results = outcomes(vr="passed", ae="passed")
        for exe in ("vr", "ae"):
            results[exe]["R1/sound"].notes["A::Play"] = "0 calls"
        # the probe watches A::Play and doesn't call it itself
        with mock.patch.object(credit, "probe_code", lambda _: {"R1/sound": ""}):
            code, text = self.run_main("credit", str(self.drafts), "--probes", "R30_*", "--write", results=results)
        self.assertEqual((code, "NONE fn A::Play: its probe says it wasn't called" in text), (1, True))
        draft = json.loads(self.drafts.read_text(encoding="utf-8"))[0]
        self.assertEqual(rows.passed(draft, "vr", results), [])

    def test_credit_asks_for_a_word_and_gives_it_to_what_was_only_watched(self):
        results = outcomes(vr="passed")
        with mock.patch.object(credit, "probe_code", lambda _: {"R1/sound": "RE::A::Play();"}):
            code, text = self.run_main("credit", str(self.drafts), "--probes", "R30_*", "--write", results=results)
        self.assertEqual((code, "proof? fn A::Play: read R1/sound" in text), (0, True))
        self.assertNotIn("proof", json.loads(self.drafts.read_text(encoding="utf-8"))[0])
        results["vr"]["R1/sound"].notes["A::Play"] = "3 calls"
        with mock.patch.object(credit, "probe_code", lambda _: {"R1/sound": ""}):
            self.run_main("credit", str(self.drafts), "--probes", "R30_*", "--write", results=results)
        self.assertEqual(json.loads(self.drafts.read_text(encoding="utf-8"))[0]["proof"], {"kind": "watched", "by": "R1/sound"})

    def test_credit_writes_a_class_by_game_and_close_follows_it(self):
        row = {"source": "libxse", "kind": "type", "name": "Box", "slice": "R1", "status": "pending"}
        ledger.save([row], self.ledger)
        self.drafts.write_text(json.dumps([{"name": "Box", "kind": "type", "status": "ported", "cl_name": "RE::Box", "exe": "0x18 bytes.", "probes": ["R1/sound"]}]), encoding="utf-8")
        results = outcomes(vr="passed", ae="passed")
        results["ae"]["R1/sound"].notes["Box"] = "0x18 x4"
        with mock.patch.object(credit, "probe_code", lambda _: {"R1/sound": ""}):
            code, text = self.run_main("credit", str(self.drafts), "--probes", "R30_*", "--write", results=results)
        self.assertEqual((code, "type Box: vr: none; ae: R1/sound" in text, "proof?" in text), (0, True, False))
        self.assertEqual(self.run_main("close", str(self.drafts), "--write", results=results)[0], 0)
        self.assertEqual([item.get("runtime") for item in ledger.load(self.ledger)[0]["evidence"]], [None, "1.11.240"])

    def test_close_writes_only_when_told_and_never_with_a_problem(self):
        before = self.ledger.read_bytes()
        code, text = self.run_main("close", str(self.drafts), results=outcomes(vr="passed"))
        self.assertEqual((code, self.ledger.read_bytes()), (0, before))
        self.assertIn("nothing written: give --write", text)
        code, text = self.run_main("close", str(self.drafts), "--write", results=outcomes(vr="failed"))
        self.assertEqual((code, self.ledger.read_bytes()), (1, before))
        self.assertIn("NOT written", text)
        code, _ = self.run_main("close", str(self.drafts), "--write", results=outcomes(vr="passed"))
        self.assertEqual(code, 0)
        self.assertEqual(ledger.load(self.ledger)[0]["status"], "ported")

    def test_outcomes_fails_on_a_failed_probe_and_not_on_a_skipped_one(self):
        self.assertEqual(self.run_main("outcomes", "vr", results=outcomes(vr="failed"))[0], 1)
        self.assertEqual(self.run_main("outcomes", "vr", results=outcomes(vr="skipped"))[0], 0)
        self.assertEqual(self.run_main("outcomes", "vr", results=outcomes())[0], 2)

    def test_a_draft_with_a_typing_error_is_refused(self):
        self.drafts.write_text(json.dumps([{**DRAFT, "probe": []}]), encoding="utf-8")
        code, text = self.run_main("close", str(self.drafts), "--write", results=outcomes(vr="passed"))
        self.assertEqual(code, 2)
        self.assertIn("unknown field probe", text)


class Results(unittest.TestCase):
    def test_another_sessions_pass_counts_and_its_failure_doesnt(self):
        with tempfile.TemporaryDirectory() as name:
            folder = Path(name)

            def write(path: str, **statuses: str) -> None:
                probes = {probe: {"status": status, "at": "2026-01-02T03:04:05Z"} for probe, status in statuses.items()}
                (folder / path).write_text(json.dumps({"probes": probes}), encoding="utf-8")

            write("vr-1.2.72.json", a="skipped", b="passed", c="failed")
            write("clean.json", a="passed", b="failed", d="failed")
            found = rows.read_results(folder=folder, others=[f"vr={folder / 'clean.json'}"])
            self.assertEqual({probe: item.status for probe, item in found["vr"].items()}, {"a": "passed", "b": "passed", "c": "failed"})
            self.assertEqual(rows.read_results("2026-01-03", folder)["vr"], {})
            for wrong in ("clean.json", "vr=nothing.json"):
                with self.assertRaises(trees.SourceError):
                    rows.read_results(folder=folder, others=[wrong])


if __name__ == "__main__":
    unittest.main()
