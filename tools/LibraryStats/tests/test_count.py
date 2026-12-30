"""That each engine function is counted once, however its lines are written, on made-up headers."""

import unittest

from tools.LibraryStats import count
from tools.LibxseSync import cpp
from tools.LibxseSync.trees import Tree

HEADER = """namespace RE
{
	class Door
	{
	public:
		void Open()
		{
			using func_t = decltype(&Door::Open);
			static REL::Relocation<func_t> func{ REL::RelocationID(11, 21) };  // VR: checked
			return func(this);
		}

		// one that is only mentioned: REL::Relocation<func_t> func{ REL::RelocationID(98, 99) };  // VR: tested
		bool Lock(int a_level)
		{
			using func_t = bool (Door::*)(int);
			static REL::Relocation<func_t> func{ REL::RelocationID(12, 22, 12, 32) };  // VR: verified, was checked
			return func(this, a_level);
		}

		bool Lock(int a_level, bool a_sound)
		{
			using func_t = bool (Door::*)(int, bool);
			static REL::Relocation<func_t> func{ REL::VariantID(13, 23, 0x1000) };
			return func(this, a_level, a_sound);
		}

#ifdef ENABLE_FALLOUT_VR
		void Close(bool a_wand)
		{
			using func_t = void (Door::*)(bool);
			static REL::Relocation<func_t> func{ REL::VariantID(0, 0, 0x2000) };  // VR: tested
			return func(this, a_wand);
		}
#else
		void Close()
		{
			using func_t = decltype(&Door::Close);
			static REL::Relocation<func_t> func{ REL::RelocationID(14, 24, 0) };  // VR: broken (another form)
			return func(this);
		}
#endif

		static constexpr REL::RelocationID SwingID{ 15, 0 };

		static void Swing()
		{
			using func_t = decltype(&Door::Swing);
			static REL::Relocation<func_t> func{ SwingID };  // VR: broken (its library lacks the ID)
			func();
		}

		static Door* GetSingleton()
		{
			static REL::Relocation<Door**> singleton{ REL::RelocationID(16, 26) };  // VR: tested
			return *singleton;
		}

		static int* GetTable()
		{
			static REL::Relocation<int(*)[8]> table{ REL::ID(17) };
			return *table;
		}

		struct Hinge
		{
			int angle;
		};
		static_assert(sizeof(Hinge) == 0x4);
	};

	struct DoorEvent
	{
		static BSTEventSource<DoorEvent>* GetEventSource()
		{
			static REL::Relocation<BSTEventSource<DoorEvent>*> source{ REL::RelocationID(18, 28) };
			return source.get();
		}
	};
	static_assert(sizeof(DoorEvent) == 0x1);

	template <class T>
	struct Holder
	{};

	enum class Side
	{
		kLeft
	};
}
"""
IDS = {
    "vr": {number: 1 for number in (11, 12, 16, 17, 18)},
    "og": {number: 1 for number in range(11, 19)},
    "ng": {number: 1 for number in range(21, 29)},
    "ae": {number: 1 for number in (21, 23, 24, 26, 28, 32)},
}


class Count(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tree = Tree("made up", "0", "2026-01-01", False, {"CommonLibF4/include/RE/Door.h": HEADER})
        cls.counts = count.count(tree, IDS)

    def test_each_function_counts_once(self):
        # Open, Lock twice as two overloads, Close once though each game has its own line, and Swing by its constant
        self.assertEqual(self.counts.functions["total"], 5)
        self.assertEqual({game: self.counts.functions[game] for game in count.GAMES}, {"vr": 4, "og": 5, "ng": 4, "ae": 4})

    def test_the_marks_add_up_to_the_functions(self):
        self.assertEqual(dict(self.counts.marks), {"checked": 1, "verified": 1, "tested": 1, "broken": 1, "": 1})
        self.assertEqual(self.counts.marks.total(), self.counts.functions["total"])

    def test_data_is_no_function(self):
        self.assertEqual((self.counts.data["total"], self.counts.data["ng"], self.counts.events), (2, 1, 1))

    def test_classes_without_templates_and_enums(self):
        self.assertEqual((self.counts.classes, self.counts.sized), (3, 2))

    def test_what_has_no_address_is_named(self):
        self.assertEqual(self.counts.unread, [])
        text = "namespace RE\n{\n\ttemplate <class T>\n\tT* As()\n\t{\n\t\tREL::Relocation<T*> type{ T::RTTI };\n\t\treturn type.get();\n\t}\n}\n"
        tree = Tree("made up", "0", "2026-01-01", False, {"CommonLibF4/include/RE/As.h": text})
        self.assertEqual(count.read_bound(tree, cpp.scan_library(tree.files)), ([], [], ["CommonLibF4/include/RE/As.h:6"]))


class Types(unittest.TestCase):
    def test_what_a_relocation_is_of(self):
        for name in ("func_t", "native_t", "void (*)(Actor*)", "bool(int)"):
            self.assertTrue(count.is_function(name), name)
        for name in ("func_t*", "std::uintptr_t", "std::uint32_t", "size_t", "Entry(*)[kCount]", "Door**", "float"):
            self.assertFalse(count.is_function(name), name)


if __name__ == "__main__":
    unittest.main()
