"""The ledger's rows, rules and checks, and the committed ledger.jsonl itself."""

import tempfile
import unittest
from pathlib import Path

from tools.LibxseSync import ledger
from tools.LibxseSync.history import Commit
from tools.LibxseSync.tests.support import side

PORTED = {
    "source": "libxse",
    "kind": "fn",
    "name": "A::Play",
    "libxse_id": 2267101,
    "slice": "S3",
    "status": "ported",
    "cl_name": "RE::A::Play",
    "ids": {"og": 55, "ng": 2267101, "vr": "id"},
    "marker": "checked",
    "evidence": [{"by": "IDMatch", "result": "sim 0.97"}],
}


def libraries(theirs: str = "func(this);", ours: str = ""):
    """
    A libxse with one function and one type, and a FO4-CommonLib with the given class body.
    """
    play = f"void Play() {{ using func_t = decltype(&A::Play); static REL::Relocation<func_t> func{{ ID::A::Play }}; {theirs} }}"
    libxse = side(include__RE__IDs="namespace RE::ID\n{\nnamespace A\n{\ninline constexpr REL::ID Play{ 2267101 };\n}\n}", include__RE__A=f"class A {{ {play} }};\nclass Extra {{ int x; }};", **{f"include__RE__{table}": "" for table in ("IDs_RTTI", "IDs_VTABLE", "IDs_NiRTTI")})
    return libxse, side(CommonLibF4__A=f"class A {{ {ours} }};", **{f"CommonLibF4__{table}": "" for table in ("RTTI_IDs", "VTABLE_IDs", "NiRTTI_IDs")})


def bound(marker: str = "  // VR: checked", ids: str = "55, 2267101") -> str:
    """
    FO4-CommonLib's binding of that function.
    """
    return f"void Play() {{ using func_t = decltype(&A::Play);\nstatic REL::Relocation<func_t> func{{ REL::RelocationID({ids}) }};{marker}\nfunc(this); }}"


class LedgerTests(unittest.TestCase):
    def test_a_row_per_item_with_the_pdb_name_as_evidence(self):
        commit = Commit("c" * 40, "2026-01-01", "fix: x", 0.5)
        found = ledger.collect(*libraries(), [commit], {2267101: "A::Play(void)"})
        self.assertEqual({row["name"]: row["kind"] for row in found.rows.values()}, {"A::Play": "fn", "Extra": "type", "c" * 40: "commit"})
        play = found.rows[("libxse", "fn", 2267101, "A::Play")]
        self.assertEqual(play["evidence"], [{"by": "PDB 1.11.221", "result": "A::Play(void)"}])
        self.assertEqual((play["status"], play["header"]), ("pending", "RE/A.h"))

    def test_update_keeps_decisions_and_is_stable(self):
        found = ledger.collect(*libraries(), [], {})
        rows = [{"source": "libxse", "kind": "type", "name": "Extra", "slice": "S4", "status": "wont-port", "note": "why"}]
        self.assertEqual([row["name"] for row in ledger.merge(rows, found)], ["A::Play"])
        self.assertEqual(ledger.merge(rows, found), [])
        self.assertEqual(rows[0]["slice"], "S4")
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "ledger.jsonl"
            ledger.save(rows, path)
            first = path.read_bytes()
            ledger.save(list(reversed(ledger.load(path))), path)
            self.assertEqual(path.read_bytes(), first)

    def test_a_binding_without_an_id_isnt_on_that_game(self):
        for ids, without in (
            ({"og": 1, "ng": 2, "vr": "id"}, set()),
            ({"og": 1, "ng": 2, "vr": None, "ae": None}, {"vr"}),
            ({"og": 1, "ng": 0, "vr": "id"}, {"ng", "ae"}),
            ({"og": 0, "ng": 0, "vr": "0x10", "ae": 3}, {"og", "ng"}),
            ({"vr": "0x10"}, set()),
            ({"og": None, "ng": None, "vr": None, "ae": None}, set()),
        ):
            self.assertEqual({exe for exe in ledger.ID_FIELDS if ledger.lacks({**PORTED, "ids": ids}, exe)}, without, ids)
        # a class's ID is its vtable's, and a declared virtual needs none
        for change in ({"kind": "type"}, {"status": "exists"}):
            self.assertFalse(ledger.lacks({**PORTED, "ids": {"og": 1, "vr": None}, **change}, "vr"))

    def test_schema_problems(self):
        self.assertEqual(ledger.problems(PORTED), [])
        self.assertEqual(ledger.problems({**PORTED, "slice": "S19"}), [])
        self.assertEqual(ledger.problems({**PORTED, "slice": "S31"}), [])
        for change, problem in (
            ({"slice": "S16"}, "slice S16"),
            ({"slice": "S32"}, "slice S32"),
            ({"status": "done"}, "status done"),
            ({"marker": "ok"}, "marker ok"),
            ({"evidence": []}, "ported without evidence"),
            ({"status": "cl-correct"}, "cl-correct without a note"),
            ({"evidence": [{"by": "probe a/b", "result": "pass"}]}, "evidence without runtime"),
            ({"typo": 1}, "unknown field typo"),
            ({"kind": "hook-site"}, "kind hook-site"),
        ):
            self.assertIn(problem, ledger.problems(PORTED | change))
        self.assertEqual(ledger.problems({"source": "mod:ROCK", "kind": "hook-site", "name": "x", "slice": "ragdoll", "status": "pending"}), [])

    def test_a_probe_cant_pass_for_a_function_the_game_hasnt(self):
        def judged(ids: dict, runtime: str, **more: object) -> list[str]:
            proof = {"by": "probe R1/sound", "runtime": runtime, "date": "2026-01-02", "commit": "abcd1234", "result": "pass"}
            return ledger.problems({**PORTED, "ids": ids, "evidence": [proof], **more})

        self.assertEqual(judged({"og": 1, "ng": 2, "vr": "id"}, "1.11.240"), [])
        self.assertEqual(judged({"og": 1, "ng": 2, "vr": None}, "vr"), ["probe R1/sound passed on vr, where the row has no ID"])
        self.assertEqual(judged({"og": None, "ng": None, "vr": "0x10", "ae": None}, "1.11.240"), ["probe R1/sound passed on 1.11.240, where the row has no ID"])
        self.assertEqual(judged({"og": 1, "ng": 0, "vr": "id"}, "1.11.240", kind="type"), [])

    def test_a_tested_binding_says_how_well_it_is_proven(self):
        tested = PORTED | {"marker": "tested"}
        self.assertEqual(ledger.problems(tested), ["tested without proof"])
        self.assertEqual(ledger.problems(tested | {"proof": {"kind": "effect", "by": "R1/sound"}}), [])
        for proof, problem in (
            ({"kind": "good", "by": "R1/sound"}, "proof {'kind': 'good', 'by': 'R1/sound'}"),
            ("effect", "proof effect"),
            ({"kind": "effect"}, "proof effect names no probe"),
            ({"kind": "partial", "by": "R1/sound"}, "proof partial doesn't say what is left out"),
            ({"kind": "effect", "by": "R1/sound", "why": ""}, "proof has an unknown field why"),
        ):
            self.assertEqual(ledger.problems(tested | {"proof": proof}), [problem])
        for proof, problem in (({"kind": "watched"}, "names no probe"), ({"kind": "result", "by": "R1/sound"}, "doesn't say what is left out")):
            self.assertEqual(ledger.problems(PORTED | {"proof": proof}), [f"proof {proof['kind']} {problem}"])
        layout = {"source": "re", "kind": "layout", "name": "A: size", "slice": "R1", "status": "ported", "cl_name": "RE::A", "marker": "tested", "evidence": [{"by": "exe", "result": "0x10"}]}
        self.assertEqual(ledger.problems(layout), [])
        self.assertEqual(ledger.proofs([tested | {"proof": {"kind": "ran", "by": "R1/sound"}}, layout]), "Proof of the tested bindings: ran 1; 0 of them verified")

    def test_a_proof_that_saw_nothing_isnt_enough_for_tested(self):
        gap = {"by": "R1/sound", "gap": "the answer"}
        for proof in ({"kind": "watched", "by": "R1/sound"}, {"kind": "result", **gap}, {"kind": "ran", "by": "R1/sound"}, {"kind": "none"}):
            row = PORTED | {"marker": "tested", "proof": proof}
            self.assertEqual(ledger.problems(row), [f"tested with proof {proof['kind']}: it stays `checked` until a probe sees what it does"])
            self.assertEqual(ledger.problems(row | {"marker": "checked"}), [])
        for proof in ({"kind": "partial", **gap}, {"kind": "mod"}):
            self.assertEqual(ledger.problems(PORTED | {"marker": "tested", "proof": proof}), [])
        # what a mod proved isn't lowered for want of a probe
        self.assertIn("what a mod proved stays `tested`", ledger.problems(PORTED | {"proof": {"kind": "mod"}})[0])

    def test_a_site_needs_its_place_and_not_only_its_bytes(self):
        site = {"source": "re", "kind": "hook-site", "name": "Horn", "slice": "R1", "status": "ported", "cl_name": "RE::HookSites::Horn", "marker": "tested", "evidence": [{"by": "exe", "result": "read"}]}
        read = {"kind": "site", "by": "R1/hook-sites"}
        self.assertEqual(ledger.problems(site | {"proof": read}), ["tested with proof site: it stays `checked` until its place is proven too"])
        self.assertEqual(ledger.problems(site | {"proof": read, "marker": "checked"}), [])
        for place in ledger.PLACES:
            self.assertEqual(ledger.problems(site | {"proof": read | {"place": place}}), [])
        self.assertEqual(ledger.problems(site | {"proof": read | {"place": "there"}, "marker": "checked"}), ["proof site with place there"])
        self.assertEqual(ledger.problems(site | {"proof": {"kind": "effect", "by": "R1/hook-sites", "place": "mod"}}), ["proof effect with place mod"])

    def test_a_row_finds_the_lines_of_its_binding(self):
        def line(number: int, name: str, *values: int) -> ledger.Marked:
            return ledger.Marked(name, set(values), "tested", "A.h", number)

        known = ledger.by_name([line(1, "Horn::Load", 12, 34), line(2, "Horn::Load", 56, 78), line(3, "HookSites::Horn", 90), line(4, "HookSites::Horn", 91)])
        found = lambda name, **ids: [item.line for item in ledger.lines_of({"cl_name": f"RE::{name}", "ids": ids}, known)]
        self.assertEqual(found("Horn::Load", og=56, ng=78, vr="id"), [2])
        # the line binds VR by its ID, and the row says which address that is
        self.assertEqual(found("Horn::Load", og=56, ng=78, vr="0x1000"), [2])
        self.assertEqual(found("Horn::Load", og=57, vr="0x1000"), [])
        # a site's function and its callee
        self.assertEqual(found("HookSites::Horn", og=90), [3, 4])

    def test_every_tested_line_of_the_headers_needs_a_row_that_proves_it(self):
        def check(*rows: ledger.Row) -> list[str]:
            return ledger.unproven(list(rows), ledger.compare.marked_lines(libraries(ours=bound("  // VR: tested"))[1]))

        tested = PORTED | {"marker": "tested"}
        proven = tested | {"proof": {"kind": "effect", "by": "R1/sound"}}
        self.assertEqual(check(proven), [])
        for rows in ((), (tested,), (tested | {"proof": {"kind": "ran", "by": "R1/sound"}},), (proven | {"ids": {"og": 56}},)):
            self.assertEqual([line.partition(": ")[2] for line in check(*rows)], ["tested, and no row proves it"])
        self.assertEqual(ledger.unproven([], ledger.compare.marked_lines(libraries(ours=bound())[1])), [])

    def test_verified_needs_the_proof_of_tested_and_a_reading_that_agrees(self):
        proof = {"kind": "effect", "by": "R1/sound"}
        reading = {"result": "agrees", "date": "2026-01-02", "by": "a blind reader", "read": ["vr"], "declared": "ab"}
        verified = PORTED | {"marker": "verified"}
        self.assertEqual(ledger.problems(verified | {"proof": proof, "reading": reading}), [])
        self.assertEqual(ledger.problems(verified | {"proof": proof, "reading": reading | {"result": "corrected", "compared": ["og", "vr"]}}), [])
        self.assertEqual(ledger.problems(verified | {"proof": proof}), ["verified without a reading"])
        self.assertEqual(ledger.problems(verified | {"proof": proof, "reading": reading | {"result": "wrong"}}), ["verified with a reading that says wrong"])
        self.assertEqual(ledger.problems(verified | {"reading": reading}), ["verified without proof"])
        self.assertEqual(ledger.problems(verified | {"proof": {"kind": "ran", "by": "R1/sound"}, "reading": reading}), ["verified with proof ran: it stays `checked` until a probe sees what it does"])
        # a reading is kept whatever the marker is
        self.assertEqual(ledger.problems(PORTED | {"reading": reading | {"result": "wrong"}}), [])
        for bad, problem in (
            ({"result": "fine"}, "reading {'result': 'fine'}"),
            (reading | {"why": ""}, "reading has an unknown field why"),
            (reading | {"read": []}, "reading without read"),
            (reading | {"read": ["flat"]}, "reading read on ['flat']"),
            (reading | {"declared": ""}, "reading without the hash of the declaration it read"),
        ):
            self.assertEqual(ledger.problems(PORTED | {"reading": bad}), [problem])
        self.assertEqual(ledger.proofs([verified | {"proof": proof}, PORTED | {"marker": "tested", "proof": proof}]), "Proof of the tested bindings: effect 2; 1 of them verified")

    def test_a_reading_is_stale_when_the_declaration_says_something_else(self):
        def lines(comment: str, code: str, marker: str = "  // VR: verified") -> list[ledger.Marked]:
            return ledger.compare.marked_lines(libraries(ours="\n" + comment + "\n" + bound(marker).replace("void Play() {", code + "\n{"))[1])

        said = lines("/**\n * Plays the sound.\n */", "void Play()")
        row = PORTED | {"marker": "verified", "proof": {"kind": "effect", "by": "R1/sound"}, "reading": {"result": "agrees", "date": "2026-01-02", "by": "a", "read": ["vr"], "declared": said[0].declared}}
        self.assertEqual(ledger.stale([row], said) + ledger.unproven([row], said), [])
        # neither a line broken elsewhere nor the marker is a change
        self.assertEqual(ledger.stale([row], lines("/**\n * Plays\n * the sound.\n */", "void Play()", "  // VR: tested")), [])
        for changed in (lines("/**\n * Stops the sound.\n */", "void Play()"), lines("/**\n * Plays the sound.\n */", "void Play(bool a_loud)"), lines("/**\n * Plays the sound.\n */", "bool Play()")):
            self.assertEqual(len(ledger.stale([row], changed)), 1)
        self.assertEqual(ledger.stale([row | {"reading": row["reading"] | {"result": "wrong"}}], lines("", "void Play()")), [])
        # a verified line needs a row whose reading agrees
        self.assertEqual([line.partition(": ")[2] for line in ledger.unproven([row | {"reading": None}], said)], ["verified, and no row has a reading that agrees"])

    def test_an_own_finding_needs_no_libxse_id(self):
        row = {"source": "re", "kind": "fn", "name": "A::Play (11)", "slice": "audit", "status": "exists"}
        self.assertEqual(ledger.problems(row), [])
        self.assertIn("no libxse_id", ledger.problems(row | {"source": "libxse"}))
        self.assertIn("source other", ledger.problems(row | {"source": "other"}))

    def test_an_item_from_a_decompilation_needs_no_libxse_id(self):
        row = {"source": "decomp:f4_decomp", "kind": "fn", "name": "A::Play", "slice": "audit", "status": "pending"}
        self.assertEqual(ledger.problems(row), [])
        self.assertEqual(ledger.problems(row | {"kind": "layout"}), [])
        self.assertIn("source f4_decomp", ledger.problems(row | {"source": "f4_decomp"}))

    def test_check_finds_a_missing_row_and_an_open_row_that_is_done(self):
        found = ledger.collect(*libraries(), [], {})
        rows = list(found.rows.values())
        self.assertEqual(ledger.check(rows, found), [])
        self.assertEqual(ledger.check(rows[1:], found), [f"{rows[0]['kind']} {rows[0]['name']}: no row, run update"])
        done = ledger.collect(*libraries(ours=bound()), [], {})
        self.assertEqual(ledger.check(rows, done), ["fn A::Play: pending, but FO4-CommonLib has it or libxse dropped it"])

    def test_check_holds_a_ported_row_to_the_header_and_to_libxse(self):
        def check(ours: str, **libxse: str) -> list[str]:
            found = ledger.collect(*libraries(ours=ours, **libxse), [], {})
            return ledger.check([row for row in found.rows.values() if row["kind"] == "type"] + [row], found)

        row = dict(PORTED)
        ledger.merge([row], ledger.collect(*libraries(ours=bound()), [], {}))
        self.assertIn("src_hash", row)
        self.assertEqual(check(bound()), [])
        self.assertEqual(check(bound("")), ["fn A::Play: the marker is missing, the ledger says checked"])
        self.assertEqual(check(bound(ids="56, 2267101")), ["fn A::Play: A::Play doesn't bind [55, 2267101]"])
        self.assertEqual(check(bound(), theirs="return func(this);"), ["fn A::Play: libxse changed it after it was ported"])

    def test_check_holds_the_marker_of_every_kind_that_names_a_marked_line(self):
        header = """
            namespace RE::HookSites
            {
                inline constexpr CallSite Tick{
                    REL::VariantID(633524, 0, 0xD83DE0),  // Main::OnIdle, VR: tested
                    REL::VariantOffset(0, 0, 0x210),
                    REL::VariantID(55, 0, 0)  // the callee, VR: broken (VR has none)
                };

                // A VR-only site.  // VR: tested
                inline constexpr CallSite Wand{ 0xF0FF6A, 0x1C22FB0 };
                inline constexpr CallSite Wand2{ 0xF0FF6B, 0x1C22FB0 };

                inline constexpr CallSite Untagged{ 0xF0FF6C, 0x1C22FB0 };
            }
            class Quest
            {
                static constexpr REL::RelocationID LoadID{ 70, 71 };  // VR: tested
                static Quest* Get()
                {
                    static REL::Relocation<Quest**> singleton{ REL::RelocationID(80, 81) };  // VR: checked
                    return *singleton;
                }
            };
            namespace Workshop { inline REL::Relocation<Node*> Wire{ REL::RelocationID(90, 91) }; }  // VR: tested
        """
        commonlib = side(CommonLibF4__A=header, **{f"CommonLibF4__{table}": "" for table in ("RTTI_IDs", "VTABLE_IDs", "NiRTTI_IDs")})
        found = ledger.collect(libraries()[0], commonlib, [], {})

        def check(kind: str, cl_name: str, marker: str, **more: object) -> list[str]:
            return ledger.check_marker({"kind": kind, "cl_name": f"RE::{cl_name}", "marker": marker, **more}, found)

        stale = ["the marker is tested, the ledger says checked"]
        self.assertEqual(check("hook-site", "HookSites::Tick", "checked", ids={"og": 633524, "ng": 0, "vr": "0xd83de0"}), stale)
        self.assertEqual(check("hook-site", "HookSites::Tick", "tested", ids={"og": 633524, "ng": None}), [])
        self.assertEqual(check("hook-site", "HookSites::Tick", "broken", ids={"og": 55}), [])
        self.assertEqual(check("hook-site", "HookSites::Wand", "checked", ids={"vr": "0xF0FF6A"}), stale)
        self.assertEqual(check("hook-site", "HookSites::Wand2", "checked"), stale)
        self.assertEqual(check("hook-site", "HookSites::Untagged", "checked"), [])
        self.assertEqual(check("global", "Quest::LoadID", "checked", ids={"og": 70, "ng": 71}), stale)
        self.assertEqual(check("global", "Workshop::Wire", "checked"), stale)
        self.assertEqual(check("fix", "Quest::Get(int)", "tested"), ["the marker is checked, the ledger says tested"])
        # a type goes by a line inside it only when the line holds the row's IDs
        self.assertEqual(check("type", "Quest", "tested", ids={"og": 80}), ["the marker is checked, the ledger says tested"])
        self.assertEqual(check("type", "Quest", "tested"), [])
        # an argument's meaning read in the exe alone is checked, whatever its function is
        self.assertEqual(check("layout", "Quest::LoadID", "checked", ids={"og": 70, "ng": 71}), [])

        rows = [*found.rows.values(), {"source": "mod:X", "kind": "global", "name": "Load", "slice": "S5", "status": "ported", "cl_name": "RE::Quest::LoadID", "marker": "checked", "evidence": [{"by": "exe", "result": "x"}]}]
        self.assertEqual(ledger.check(rows, found), [f"global Load: {stale[0]}", *ledger.unproven(rows, found.marked)])

    def test_slice_rules(self):
        rules = ledger.SliceRules()
        for name, slice_ in (
            ("BSSoundHandle::Play", "S3"),
            ("hknpConvexShape::CreateFromAabb", "S6"),
            ("hknpBSWorld::SetBodyKeyframed", "S7"),
            ("hknpBSWorld::SetBodyVelocity", "S5"),
            ("ActorKill::Event", "S10"),
            ("NiTransform::Invert", "S2"),
            ("GridCellArray::Get", "S13"),
            ("SomethingNew", "S18"),
        ):
            self.assertEqual(rules.place(name), slice_, name)
        self.assertTrue(all(ledger.is_slice(slice_) for slice_, _ in rules.rules))


class CommittedLedgerTests(unittest.TestCase):
    def test_every_row_is_valid_unique_and_in_its_place(self):
        rows = ledger.load()
        self.assertTrue(rows)
        self.assertEqual([(row["name"], ledger.problems(row)) for row in rows if ledger.problems(row)], [])
        keys = [ledger.key(row) for row in rows]
        self.assertEqual(len(keys), len(set(keys)))
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "ledger.jsonl"
            ledger.save(rows, path)
            self.assertEqual(path.read_text(encoding="utf-8"), ledger.LEDGER.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
