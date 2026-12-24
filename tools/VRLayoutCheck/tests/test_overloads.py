"""The overload check: MSVC's name decoration, the declarations it compiles again, and NiStream's Load as FO4-CommonLib
declared it before the fix, against functions that do what the game's do. The last case reads the real exes and compiles
the headers of that commit; it is skipped until the cache has the exes, and takes about a minute.
"""

import io
import itertools
import random
import shutil
import tarfile
import unittest
from dataclasses import dataclass, field

from tools.IDMatch.exes import EXES
from tools.IDMatch.functions import CACHE
from tools.LibxseSync import compare, trees
from tools.VRLayoutCheck import overloads
from tools.VRLayoutCheck.flow import Flow
from tools.VRLayoutCheck.headers import Declared

# FO4-CommonLib before NiStream's Load and Save were declared in reverse
BEFORE_FIX = "c2e2188"


@dataclass
class Made:
    name: str
    bases: list = field(default_factory=list)
    tables: dict = field(default_factory=dict)


class MadeExe:
    """
    An exe of one class whose vtable slots are given as functions.
    """

    def __init__(self, name: str, slots: dict[int, int], flows: dict[int, Flow]):
        self.classes = {name: Made(name, tables={0: (0, max(slots) + 1)})}
        self.slots, self.flows = slots, flows

    def slot(self, name: str, part: int, slot: int) -> int | None:
        return self.slots.get(slot)


def nistream(order: list[str]) -> list[overloads.Overload]:
    """
    NiStream's three Load overloads, declared in the order given by their parameter.
    """
    params = {"path": ["const char* a_fileName"], "buffer": ["char* a_buffer", "std::uint64_t a_bufferSize"], "stream": ["NiBinaryStream* a_istr"]}
    return [overloads.Overload("NiStream", "Load", params[key], "bool", "", f"NiStream.h:{40 + i}", "", None) for i, key in enumerate(order)]


def game_load() -> MadeExe:
    """
    The game's NiStream Load slots: 01 reads the stream's vtable, 02 hands the buffer and its size to a memory stream's
    constructor, 03 copies the path (hands it to the CRT); as 1.10.163's 85643, 5468 and 645317 do.
    """
    flows = {
        0x100: Flow(0x100, accesses=[(1, 0, 8, "r", 0)], uses={"rcx": 8, "rdx": 8}),
        0x200: Flow(0x200, calls=[(0x900, 0, {"rdx": ("p", 1, 0), "r8": ("p", 2, 0)})], uses={"rcx": 8}, hands={"rdx", "r8"}),
        0x300: Flow(0x300, uses={"rcx": 8, "rdx": 8}),
        0x900: Flow(0x900, uses={"rcx": 8, "rdx": 8, "r8": 8}),
    }
    return MadeExe("NiStream", {1: 0x100, 2: 0x200, 3: 0x300}, flows)


def evaluate(declared: list[overloads.Overload]) -> overloads.Finding:
    """
    The finding for NiStream's Load with MSVC's slots for the declarations: the reverse of their order.
    """
    layouts = {"flat": {"NiStream": Declared("NiStream", 8, tables={0: {1: "NiStream::Load", 2: "NiStream::Load", 3: "NiStream::Load"}})}}
    layouts["flat"]["NiBinaryStream"] = Declared("NiBinaryStream", 8, tables={0: {0: "NiBinaryStream::{dtor}"}})
    slots = {"flat": {i: 3 - i for i in range(3)}}
    return overloads.evaluate(declared, slots, layouts, {"og": game_load()})[0]


class Decoration(unittest.TestCase):
    def test_numbers(self):
        self.assertEqual(overloads.number("7"), 8)
        self.assertEqual(overloads.number("CA@"), 0x20)
        self.assertEqual(overloads.number("BAA@"), 0x100)

    def test_a_thunk_names_its_offset(self):
        match = overloads.THUNK.search("lea rax, OFFSET FLAT:??_9__ovl_12@RE@@$BDA@AA ; RE::__ovl_12::`vcall'{48}'")
        self.assertEqual((match.group(2), overloads.number(match.group(3))), ("12", 0x30))


class Declarations(unittest.TestCase):
    def test_declared_again_as_an_override(self):
        text = "\t\t// add\n\t\tvirtual bool Load(const char* a_fileName) = 0;  // 03\n\t\tvirtual void Other();\n"
        self.assertEqual(overloads.declaration(text, 2), "bool Load(const char* a_fileName)")
        text = "\t\tvirtual bool Get(std::uint32_t a_id,\n\t\t\tfloat& a_out) const override { return false; }\n"
        self.assertEqual(overloads.declaration(text, 1), "bool Get(std::uint32_t a_id, float& a_out) const")

    def test_parameter_kinds(self):
        layouts = {"NiBinaryStream": Declared("NiBinaryStream", 8, tables={0: {}})}
        kinds = [overloads.kind(param, layouts) for param in ("const char* a_path", "float& a_out", "bool& a_out", "std::uint64_t& a_size", "NiBinaryStream* a_stream", "float a_scale")]
        self.assertEqual(kinds, [("string", 0), ("out", 4), ("out", 1), ("out", 8), ("object", 0), ("float", 0)])
        self.assertEqual(overloads.strip_names(["[[maybe_unused]] const BSStringT<char>& a_string", "std::size_t a_size = 0"]), ["const BSStringT<char>&", "std::size_t"])


class NiStreamLoad(unittest.TestCase):
    def test_declared_in_the_games_order_is_wrong(self):
        # as FO4-CommonLib had it: MSVC put Load(path) in slot 01 and Load(stream) in 03
        finding = evaluate(nistream(["stream", "buffer", "path"]))
        self.assertEqual(sorted((wrong.label(), right.label()) for wrong, right in finding.wrong), [("Load(NiBinaryStream*)", "Load(const char*)"), ("Load(const char*)", "Load(NiBinaryStream*)")])

    def test_declared_in_reverse_is_right(self):
        finding = evaluate(nistream(["path", "buffer", "stream"]))
        self.assertEqual((finding.wrong, finding.tied), ([], False))


class Accepting(unittest.TestCase):
    """
    accepted.toml's kind "overloads": one set of one class, by the whole order the game contradicts.
    """

    BETTER = [["Load(NiBinaryStream*)", "Load(const char*)"], ["Load(const char*)", "Load(NiBinaryStream*)"]]
    ENTRY = {"class": "NiStream", "runtimes": ["1.10.163"], "kind": "overloads", "name": "Load", "better": BETTER, "reason": "A false positive."}

    def test_the_set_it_names(self):
        finding = evaluate(nistream(["stream", "buffer", "path"]))
        self.assertEqual(overloads.accept([finding], [self.ENTRY]), [])
        self.assertEqual(finding.reason, "A false positive.")

    def test_no_other_order_function_or_runtime(self):
        for other in ({"better": self.BETTER[:1]}, {"name": "Save"}, {"runtimes": ["1.10.984"]}, {"class": "NiObject"}):
            finding = evaluate(nistream(["stream", "buffer", "path"]))
            self.assertEqual(len(overloads.accept([finding], [{**self.ENTRY, **other}])), 1)
            self.assertEqual(finding.reason, "")


class OrderSearch(unittest.TestCase):
    """
    The search a set of more than eight overloads goes through, against the enumeration of every order.
    """

    def test_the_verdicts_of_the_full_enumeration(self):
        # scores in the steps fit() gives, so that ties and near ties come up; half the tables favour the declared order
        made, seen = random.Random(18), set()
        for size in range(2, 7):
            for _ in range(150):
                bonus = made.choice((0.0, 1.0))
                score = [[made.randrange(-8, 9) / 4 + (bonus if i == j else 0.0) for j in range(size)] for i in range(size)]
                full = overloads.verdict(score, itertools.permutations(range(size)))
                found = overloads.verdict(score, overloads.search_orders(score))
                self.assertEqual((full[0] is None, full[1]), (found[0] is None, found[1]), score)
                if full[0]:
                    totals = [sum(score[i][column] for i, column in enumerate(order)) for order in (full[0], found[0])]
                    self.assertAlmostEqual(totals[0], totals[1])
                seen.add((full[0] is None, full[1]))
        self.assertEqual(seen, {(False, False), (True, False), (True, True)})

    def test_a_large_set_is_searched(self):
        size = 14
        right = [[1.0 if i == j else 0.0 for j in range(size)] for i in range(size)]
        self.assertEqual(overloads.verdict(right), (None, False))
        # two declarations that swapped their slots
        swapped = [right[1], right[0], *right[2:]]
        self.assertEqual(overloads.verdict(swapped), ((1, 0, *range(2, size)), False))
        self.assertEqual(overloads.verdict([[0.0] * size for _ in range(size)]), (None, True))


@unittest.skipUnless(shutil.which("git") and all((CACHE / f"{EXES[name].removesuffix('.exe')}.flow.pickle").is_file() for name in ("og", "vr")), "needs the exes' cache")
class NiStreamOnTheExes(unittest.TestCase):
    """
    FO4-CommonLib's NiStream at the commit before the fix, compiled by MSVC, against 1.10.163 and VR.
    """

    def test_the_commit_before_the_fix(self):
        from tools.IDMatch.exes import load
        from tools.VRLayoutCheck.binary import Binary
        from tools.VRLayoutCheck.flow import read_flows
        from tools.VRLayoutCheck.headers import read_layouts

        repo, folder = trees.source_path("fo4_commonlib"), CACHE / "overloads-test"
        shutil.rmtree(folder, ignore_errors=True)
        tarfile.open(fileobj=io.BytesIO(trees.git(repo, "archive", "--format=tar", BEFORE_FIX, "CommonLibF4/include"))).extractall(folder, filter="data")
        side = compare.load(trees.read_commonlib(BEFORE_FIX))
        found = [overload for overload in overloads.candidates(side) if overload.owner == "NiStream"]
        slots = overloads.read_slots(side, found, folder / "CommonLibF4" / "include", "overloads-test")
        binaries = {name: Binary(load(name), read_flows(load(name))) for name in ("og", "vr")}
        # the vtables name a slot by its function's name only, so today's layouts place the overloads as well
        results = overloads.evaluate(found, slots, read_layouts(), binaries)
        wrong = {(result.runtime, result.name) for result in results if result.wrong}
        self.assertEqual({("og", "Load"), ("vr", "Load")} - wrong, set())


if __name__ == "__main__":
    unittest.main()
