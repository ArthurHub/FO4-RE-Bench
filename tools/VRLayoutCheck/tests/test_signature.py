"""A declaration beside the code it calls."""

import unittest
from collections import Counter

from tools.LibxseSync import compare
from tools.LibxseSync.tests.support import side
from tools.LibxseSync.trees import Tree
from tools.VRLayoutCheck import signature
from tools.VRLayoutCheck.callers import Calls
from tools.VRLayoutCheck.flow import Flow
from tools.VRLayoutCheck.headers import Declared

HEADER = """
namespace RE
{
    class Actor
    {
    public:
        float Speed(float a_scale, bool a_run) { using func_t = decltype(&Actor::Speed); static REL::Relocation<func_t> func{ REL::ID(1) }; return func(this, a_scale, a_run); }
        NiPoint3 Where() { using func_t = decltype(&Actor::Where); static REL::Relocation<func_t> func{ REL::ID(2) }; return func(this); }
        void Delay() { using func_t = void (*)(float); static REL::Relocation<func_t> func{ REL::ID(3) }; func(1.0f); }
        static void Many(int a, int b, int c, int d, int e) { using func_t = decltype(&Actor::Many); static REL::Relocation<func_t> func{ REL::ID(4) }; func(a, b, c, d, e); }
        bool Hit(int a) { using func_t = decltype(&Actor::Hit); static REL::Relocation<func_t> func{ REL::ID(5) }; return func(this, a); }
        static Handle Find(int a) { using func_t = decltype(&Actor::Find); static REL::Relocation<func_t> func{ REL::ID(6) }; return func(a); }
        STATE State() { using func_t = decltype(&Actor::State); static REL::Relocation<func_t> func{ REL::ID(7) }; return func(this); }
        static void Print(const char* a_text, ...) { using func_t = decltype(&Actor::Print); static REL::Relocation<func_t> func{ REL::ID(8) }; func(a_text); }
        void Both(float a_time) { using begin_t = void (*)(Actor*); using end_t = void (*)(Actor*, float); static REL::Relocation<begin_t> begin{ REL::ID(9) }; begin(this);
            static REL::Relocation<end_t> end{ REL::ID(10) }; end(this, a_time); }
        static void Reset(int a);
        bool Follow(ActorHandle a_target, bool a_run) { using func_t = decltype(&Actor::Follow); static REL::Relocation<func_t> func{ REL::ID(11) }; return func(this, a_target, a_run); }
        void Hold(Pointer<Actor> a_actor, const Key a_key) { using func_t = decltype(&Actor::Hold); static REL::Relocation<func_t> func{ REL::ID(12) }; func(this, a_actor, a_key); }
        void Aim(const ActorHandle& a_target, Where a_where) { using func_t = decltype(&Actor::Aim); static REL::Relocation<func_t> func{ REL::ID(13) }; func(this, a_target, a_where); }
    };
    enum class STATE : std::uint32_t { kNone };
    template <class T>
    class RefHandle { public: RefHandle() = default; RefHandle(const RefHandle&) noexcept = default; ~RefHandle() { value = 0; } std::uint32_t value; };
    using ActorHandle = RefHandle<Actor>;
    template <class T>
    class Pointer { public: Pointer(const Pointer& a_other) { ++*a_other.count; } T* count; };
    struct Key : public Pointer<Actor> { public: };
    struct Where { public: float x; float y; float z; };
}
"""
PLACES = {number: number * 0x1000 for number in range(1, 14)}
TYPES = {"NiPoint3": Declared("NiPoint3", 12), "Handle": Declared("Handle", 4), "RefHandle<Actor>": Declared("RefHandle<Actor>", 4), "Pointer<Actor>": Declared("Pointer<Actor>", 8), "Key": Declared("Key", 8), "Where": Declared("Where", 12)}


class Reading(unittest.TestCase):
    def read(self, number: int, calls: Calls | None = None, **code: object) -> signature.Signature:
        """
        The signature of the function with an ID, given its flow and the game's calls of it.
        """
        flows = {PLACES[number]: Flow(PLACES[number], **code)}
        found = signature.read_signatures(side(RE__Actor=HEADER), PLACES, flows, TYPES, calls={PLACES[number]: calls} if calls else None)
        return next(item for item in found if item.rva == PLACES[number])

    def test_where_arguments_go(self):
        self.assertEqual(self.read(1, uses={}).declared, ["rcx", "xmm1", "r8"])
        self.assertEqual(self.read(4, uses={}).declared, ["rcx", "rdx", "r8", "r9", "stack+0x28"])

    def test_the_type_a_body_spells_out(self):
        self.assertEqual(self.read(3, uses={"xmm0": 4}).problems, [])

    def test_more_or_other_arguments(self):
        self.assertIn("reads r9, argument 4, and 3 are declared", self.read(1, uses={"rcx": 8, "r9": 8}).problems)
        self.assertIn("reads argument 2 from rdx, and xmm1 is declared", self.read(1, uses={"rcx": 8, "rdx": 4}).problems)
        self.assertEqual(self.read(4, uses={"rcx": 8}, stack=[0x28]).problems, [])
        self.assertEqual(len(self.read(4, uses={"rcx": 8}, stack=[0x30]).problems), 1)

    def test_a_jump_to_a_function_with_an_argument_added(self):
        there = Flow(0x9000, uses={"rcx": 8, "rdx": 8})
        for hands, reads in (({"rcx", "r8"}, {"rcx": 8}), ({"rcx", "rdx"}, {"rcx": 8, "rdx": 8})):
            flows = {PLACES[2]: Flow(PLACES[2], tail=True, calls=[(0x9000, 1, {})], hands=hands), 0x9000: there}
            found = next(item for item in signature.read_signatures(side(RE__Actor=HEADER), PLACES, flows, {}) if item.rva == PLACES[2])
            self.assertEqual(found.read, reads)

    def test_a_class_by_value_takes_a_hidden_buffer(self):
        found = self.read(2, uses={"rcx": 8, "rdx": 8}, gives={1})
        self.assertEqual((found.declared, found.problems, found.looks), (["rcx", "rdx"], [], []))
        found = self.read(2, uses={"rcx": 8, "rdx": 8})
        self.assertEqual((found.problems, found.looks), ([], ["declared to return a 12-byte class, and doesn't return the hidden buffer in rdx"]))

    def test_a_small_class_from_a_static_function(self):
        # in rax if it is trivial, so only the compiler can tell
        self.assertEqual(self.read(6, uses={"rcx": 4}, results={("rax", "eax")}).looks, [])
        self.assertEqual(self.read(6, uses={"rcx": 8, "rdx": 4}, gives={0}).problems, [])
        self.assertEqual(len(self.read(6, uses={"rcx": 8, "rdx": 4}, gives={0}).looks), 1)

    def test_a_buffer_another_function_hands_back(self):
        flows = {0x2000: Flow(0x2000, uses={"rcx": 8, "rdx": 8}, calls=[(0x9000, 4, {"rcx": ("p", 1, 0)})], passes={4}), 0x9000: Flow(0x9000, gives={0})}
        found = signature.read_signatures(side(RE__Actor=HEADER), PLACES, flows, TYPES)
        self.assertEqual(next(item.looks for item in found if item.rva == 0x2000), [])

    def test_an_enum_is_a_plain_value(self):
        self.assertEqual(self.read(7, uses={"rcx": 8}, results={("rax", "eax")}).looks, [])
        self.assertEqual(self.read(7, uses={"rcx": 8, "rdx": 8}).problems, ["reads rdx, argument 2, and 1 are declared"])

    def test_a_value_used_as_an_address(self):
        found = "uses rdx as an address, and `ActorHandle a_target` is passed by value"
        self.assertEqual(self.read(11, uses={"rcx": 8, "rdx": 8, "r8": 1}, accesses=[(1, 0, 4, "r", 3)]).problems, [found])
        self.assertEqual(self.read(11, uses={"rcx": 8, "rdx": 4, "r8": 1}, accesses=[(0, 0x10, 4, "r", 3)]).problems, [])

    def test_a_value_used_as_an_address_by_a_callee(self):
        for access, count in (((0, 0, 4, "r", 1), 1), ((1, 0, 4, "r", 1), 0)):
            flows = {PLACES[11]: Flow(PLACES[11], hands={"rcx", "rdx", "r8"}, calls=[(0x20000, 2, {"rcx": ("p", 1, 0)})]), 0x20000: Flow(0x20000, accesses=[access])}
            found = next(item for item in signature.read_signatures(side(RE__Actor=HEADER), PLACES, flows, TYPES) if item.rva == PLACES[11])
            self.assertEqual(len(found.problems), count)

    def test_a_class_passed_as_the_address_of_a_copy(self):
        # one with a copy constructor of its own or its base's, and one of an odd size
        self.assertEqual(self.read(12, uses={"rcx": 8, "rdx": 8, "r8": 8}, accesses=[(1, 0, 8, "r", 1), (2, 0, 8, "r", 2)]).problems, [])
        self.assertEqual(self.read(13, uses={"rcx": 8, "rdx": 8, "r8": 8}, accesses=[(1, 0, 4, "r", 1), (2, 8, 4, "r", 2)]).problems, [])

    def test_any_number_of_arguments(self):
        self.assertEqual(self.read(8, uses={"rcx": 8, "rdx": 8, "r8": 8, "r9": 8}, stack=[0x28]).problems, [])

    def test_a_function_that_calls_two(self):
        self.assertEqual((self.read(9, uses={"rcx": 8}).declared, self.read(10, uses={"rcx": 8, "xmm1": 4}).declared), (["rcx"], ["rcx", "xmm1"]))

    def test_an_argument_the_callers_pass_and_the_code_ignores(self):
        passed = Calls(4, Counter(rcx=4, rdx=3))
        self.assertEqual(self.read(5, uses={"rcx": 8}).looks, ["doesn't read rdx"])
        self.assertEqual(self.read(5, passed, uses={"rcx": 8}).looks, [])
        self.assertEqual(self.read(5, Calls(4, Counter(rcx=4, rdx=1)), uses={"rcx": 8}).looks, ["doesn't read rdx, and its callers don't fill it in"])

    def test_results(self):
        both = {"rcx": 8, "rdx": 4}
        fine = {"uses": both, "results": {("rax", "rax"), ("xmm0", "none")}}
        self.assertEqual(self.read(5, Calls(4, taken=Counter({("rax", 1): 4})), **fine).looks, [])
        self.assertEqual(self.read(5, Calls(4, taken=Counter({("rax", 8): 4})), **fine).looks, ["declared bool, and its callers read all of rax"])
        self.assertEqual(self.read(5, uses=both, returns="xmm0", results={("rax", "none"), ("xmm0", "xmm0")}).looks, ["returns in xmm0"])
        self.assertEqual(self.read(5, uses=both, results={("rax", "none"), ("xmm0", "none")}).looks, ["declared to return a value, and leaves rax as it was"])
        whole = {"rcx": 8, "xmm1": 4, "r8": 1}
        self.assertEqual(self.read(1, Calls(4, taken=Counter({("rax", 4): 4})), uses=whole).looks, ["declared to return a float, and its callers read rax"])
        self.assertEqual(self.read(1, uses=whole, results={("rax", "call"), ("xmm0", "call")}).looks, [])


class Binding(unittest.TestCase):
    def test_the_address_on_each_runtime(self):
        text = "namespace RE { class A { void Go() { using func_t = decltype(&A::Go); static REL::Relocation<func_t> func{ REL::RelocationID(1, 2, 3, 4) }; func(this); } }; }"
        ids = {1: 0x10, 2: 0x20, 3: 0x30, 4: 0x40}
        found = {runtime: [rva for _, rva in signature.bound(side(RE__A=text), ids, runtime)] for runtime in ("og", "ng", "ae", "vr")}
        self.assertEqual(found, {"og": [0x10], "ng": [0x20], "ae": [0x40], "vr": [0x30]})
        self.assertEqual(signature.bound(side(RE__A=text.replace("(1,", "(0,")), {0: 0x90, **ids}, "og"), [])

    def test_static_from_the_header(self):
        """
        A definition outside its class doesn't say that it is static.
        """
        header = "namespace RE { class A { static void Go(int a); }; }"
        source = "namespace RE { void A::Go(int a) { using func_t = decltype(&A::Go); static REL::Relocation<func_t> func{ REL::ID(1) }; func(a); } }"
        both = compare.load(Tree("test", "0" * 40, "2026-01-01", False, {"RE/A.h": header, "RE/A.cpp": source}))
        self.assertEqual([item.function.static for item, _ in signature.bound(both, {1: 0x10})], [True])


class Accepting(unittest.TestCase):
    def test_what_an_entry_says(self):
        def found() -> signature.Signature:
            return signature.Signature("RE::Actor::Hit", "RE/Actor.h:9", 0x5000, [], looks=["doesn't read rdx"])

        entry = {"class": "RE::Actor::Hit", "runtimes": ["VR 1.2.72"], "kind": "signature", "says": ["doesn't read rdx"], "reason": "why"}
        item = found()
        self.assertEqual((signature.accept([item], [entry], "VR 1.2.72"), item.reason), ([], "why"))
        item = found()
        self.assertEqual((len(signature.accept([item], [entry | {"says": ["doesn't read r8"]}], "VR 1.2.72")), item.reason), (1, ""))
        self.assertEqual(signature.accept([item], [entry], "1.10.163"), [])

    def test_what_fails(self):
        """
        A contradiction without a reason; not one that is accepted, and not a finding for a look.
        """
        bad, judged, look = (signature.Signature(name, "RE/Actor.h:9", 0x5000, []) for name in ("Bad", "Judged", "Look"))
        bad.problems, judged.problems, judged.reason, look.looks = ["reads r8"], ["reads r8"], "why", ["doesn't read rdx"]
        self.assertEqual(signature.contradicted([bad, judged, look]), [bad])


if __name__ == "__main__":
    unittest.main()
