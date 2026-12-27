"""The index of the source tree: functions, names, references, size and offset statements, and class declarations.

It is one SQLite file in cache/, made from the clone's fixed commit in about four minutes and used by every command.
"""

import functools
import re
import sqlite3
from collections import Counter, defaultdict
from collections.abc import Iterable
from pathlib import Path

from tools.DecompIndex import blocks, layouts, names, source
from tools.LibxseSync.trees import SourceError
from tools.ModREIndex.image import IMAGE_BASE

CACHE = Path(__file__).resolve().parent / "cache"
# raise it when what is kept changes
VERSION = 3
SCHEMA = """
create table about(key text primary key, value text);
create table file(id integer primary key, path text);
create table function(address integer primary key, name text, symbol text, size integer, file integer, line integer, kind text, note text);
create table other_name(address integer, name text, how text, kind text, uses integer);
create table reference(source integer, target integer, primary key(source, target)) without rowid;
create table statement(class text, member text, value integer, place integer, note text);
create table layout(id integer primary key, members text);
create table copy(class text, bare text, layout integer, size integer, bases text, place integer, line integer, note text);
"""
INDEXES = """
create index by_target on reference(target);
create index by_other_address on other_name(address);
create index by_bare on copy(bare);
create index by_statement on statement(class);
"""
OWN = re.compile(r"@f4m_([0-9a-f]+)@")
SIZE = re.compile(r"sizeof\s*\(\s*(?:struct |class )?([\w:]+)\s*\)\s*==\s*(0x[0-9a-fA-F]+|\d+)")
OFFSET = re.compile(r"offsetof\s*\(\s*([\w:]+)\s*,\s*([\w.]+)\s*\)\s*==\s*(0x[0-9a-fA-F]+|\d+)")
UNNAMED = re.compile(rf"{layouts.UNNAMED}\d+")
# a class or type parameter with such a name stands for no class of the game
MADE_UP = re.compile(r"(?:^|::)(?:hkl_t\d+|T\d?|_\w+)$")


def path_of_index() -> Path:
    """
    Where the index of the fixed commit is.
    """
    return CACHE / f"f4_decomp-{source.COMMIT[:8]}-{VERSION}.sqlite"


def is_ready() -> bool:
    """
    Whether the index exists.
    """
    return path_of_index().is_file()


@functools.cache
def connect() -> sqlite3.Connection:
    """
    The index, built first when there is none.
    """
    path = path_of_index()
    if not path.is_file():
        print(f"building {path.name} from the clone, about four minutes ...", flush=True)
        build(path)
    return sqlite3.connect(f"file:{path.as_posix()}?mode=ro", uri=True)


def build(path: Path) -> None:
    """
    Reads the whole tree once and writes the index. A run that is cut short leaves no index behind.
    """
    path.parent.mkdir(exist_ok=True)
    making = path.with_suffix(".tmp")
    making.unlink(missing_ok=True)
    database = sqlite3.connect(making)
    database.executescript("pragma journal_mode=off; pragma synchronous=off;" + SCHEMA)
    try:
        fill(database, source.read_all())
        database.executescript(INDEXES)
        database.execute("insert into about values('commit', ?)", (source.COMMIT,))
        database.commit()
    finally:
        database.close()
    making.replace(path)


def fill(database: sqlite3.Connection, files: Iterable[tuple[str, str]]) -> None:
    """
    Puts every file into the index. The unit lists come first: they say which functions a source file has.
    """
    units: dict[str, dict] = {}
    waiting: list[tuple[str, str]] = []
    headers: dict[str, str] = {}
    reader = Reader(database)
    for path, text in files:
        if path.endswith(".json"):
            units.update((unit["source"], unit) for unit in source.units(text))
        elif path.startswith("include/"):
            headers[path] = text
        elif units:
            reader.source(path, text, units.get(path))
        else:
            waiting.append((path, text))
    if not units:
        raise SourceError("build/units has no unit list")
    for path, text in waiting:
        reader.source(path, text, units.get(path))
    for path, text in headers.items():
        reader.header(path, text)
    reader.finish()


class Reader:
    """
    Fills the index file by file.
    """

    def __init__(self, database: sqlite3.Connection):
        self.database = database
        self.files: dict[str, int] = {}
        self.layouts: dict[str, int] = {}
        self.used: dict[tuple[int, str], int] = Counter()
        self.said: dict[tuple[int, str], tuple[int, str]] = {}
        self.loose = 0

    def file(self, path: str) -> int:
        """
        A file's number.
        """
        if path not in self.files:
            self.files[path] = len(self.files) + 1
            self.database.execute("insert into file values(?, ?)", (self.files[path], path))
        return self.files[path]

    def source(self, path: str, text: str, unit: dict | None) -> None:
        """
        One source file with its unit: its functions, what they refer to, and what they declare.
        """
        if unit is None:
            return
        listed = {int(function["address"], 16): function for function in unit["functions"]}
        cut = blocks.split(text, next(iter(listed)))
        for block in cut:
            if function := listed.get(block.address):
                self.function(path, block, function)
                self.declarations(block.text, block.address - IMAGE_BASE, block.line)
        self.references(unit["symbols"], cut, listed)

    def function(self, path: str, block: blocks.Block, listed: dict) -> None:
        """
        One function's row, with the note about its name.
        """
        name = names.undecorate(listed["symbol"])
        note = blocks.origin(block, called(name)) if names.is_name(name) else ""
        kind = names.origin_kind(note) if names.is_name(name) else ""
        row = (block.address - IMAGE_BASE, name, listed["symbol"], listed["size"], self.file(path), block.line, kind, note[:120])
        self.database.execute("insert or replace into function values(?, ?, ?, ?, ?, ?, ?, ?)", row)
        for address, said, note in blocks.called_by_address(block.text):
            uses = self.said.get((address - IMAGE_BASE, said), (0, ""))
            self.said[address - IMAGE_BASE, said] = (uses[0] + 1, uses[1] or note)

    def references(self, symbols: dict[str, str | list[str]], cut: list[blocks.Block], listed: dict[int, dict]) -> None:
        """
        Which function refers to which address. A symbol in a function's own namespace is that function's; another
        belongs to the functions whose text has its bare name.
        """
        for symbol, places in symbols.items():
            if symbol.startswith(("__real@", "__xmm@", "??_C@")):
                continue
            name = names.undecorate(symbol)
            owners = {int(own, 16) for own in OWN.findall(symbol)} & listed.keys()
            if not owners and len(listed) == 1:
                owners = set(listed)
            if not owners:
                word = re.compile(rf"(?<!\w){re.escape(called(name).lstrip('~'))}(?!\w)")
                owners = {block.address for block in cut if word.search(block.text)}
                self.loose += not owners
            for place in places if isinstance(places, list) else [places]:
                target = int(place, 16) - IMAGE_BASE
                if names.is_name(name):
                    self.used[target, name] += max(1, len(owners))
                rows = [(owner - IMAGE_BASE, target) for owner in owners if owner - IMAGE_BASE != target]
                self.database.executemany("insert or ignore into reference values(?, ?)", rows)

    def declarations(self, text: str, place: int, line: int, outside: dict[str, tuple[int, int]] | None = None) -> None:
        """
        The classes a text declares and what it states of their sizes and offsets.
        """
        if "sizeof" in text or "offsetof" in text:
            self.statements(text, place)
        if "class" not in text and "struct" not in text and "union" not in text:
            return
        for copy in layouts.read(text, (outside or HEADER_TYPES).get):
            if not copy.members and not copy.virtuals or names.PLACEHOLDER.search(copy.name) or MADE_UP.search(copy.name):
                continue
            packed = pack(copy)
            if packed not in self.layouts:
                self.layouts[packed] = len(self.layouts) + 1
                self.database.execute("insert into layout values(?, ?)", (self.layouts[packed], packed))
            note = blocks.note_above(text, copy.start) or next((match[1].strip() for match in blocks.NOTE.finditer(text, *copy.body)), "")
            where = line + text.count("\n", 0, copy.start)
            row = (copy.name, names.bare(copy.name), self.layouts[packed], copy.size, ", ".join(copy.bases), place, where, note[:60])
            self.database.execute("insert into copy values(?, ?, ?, ?, ?, ?, ?, ?)", row)

    def statements(self, text: str, place: int) -> None:
        """
        The static_asserts, and the arrays of a size that depends on one, about a class's size or a member's offset.
        """
        for match in SIZE.finditer(text):
            if not names.PLACEHOLDER.search(match[1]) and not MADE_UP.search(match[1]) and match[1] not in layouts.SIZES:
                self.database.execute("insert into statement values(?, '', ?, ?, ?)", (match[1], int(match[2], 0), place, blocks.note_above(text, match.start())[:60]))
        for match in OFFSET.finditer(text):
            if not names.PLACEHOLDER.search(match[1]) and not MADE_UP.search(match[1]):
                self.database.execute("insert into statement values(?, ?, ?, ?, '')", (match[1], match[2], int(match[3], 0), place))

    def header(self, path: str, text: str) -> None:
        """
        A shared header: its classes, with the file's number below zero as their place.
        """
        self.declarations(text, -self.file(path), 1)

    def finish(self) -> None:
        """
        The names other functions give to what they refer to, where the thing's own symbol isn't that name already.
        """
        own = dict(self.database.execute("select address, name from function"))
        rows = [(address, name, "reference", "", uses) for (address, name), uses in self.used.items() if own.get(address) != name]
        rows += [(address, name, "comment", names.origin_kind(note), uses) for (address, name), (uses, note) in self.said.items() if own.get(address) != name]
        self.database.executemany("insert into other_name values(?, ?, ?, ?, ?)", rows)
        self.database.execute("insert into about values('references tied to no function', ?)", (str(self.loose),))


# the types of the shared headers that most copies hold by value, with their size and alignment
HEADER_TYPES = {
    "NiMatrix3": (48, 16),
    "NiTransform": (64, 16),
    "NiPoint3A": (16, 16),
    "NiPoint2": (8, 4),
    "NiPoint4": (16, 4),
    "NiBound": (16, 16),
    "NiColor": (12, 4),
    "NiColorA": (16, 4),
    "BSSpinLock": (8, 4),
    "BSNonReentrantSpinLock": (4, 4),
    "BSReadWriteLock": (8, 4),
    "hkAabb": (32, 16),
    "hkTransformf": (64, 16),
    "hkRotationf": (48, 16),
    "hkQuaternionf": (16, 16),
    "hkSimdFloat32": (16, 16),
}


def called(name: str) -> str:
    """
    What a function is called where it is defined: a destructor's name also stands for what the compiler makes of it.
    """
    last = names.bare(name)
    if last.startswith("`") and "destructor" in last:
        return "~" + names.bare("::".join(names.split(name)[:-1]) or name)
    return last


def pack(copy: layouts.Copy) -> str:
    """
    A class's members as one text: `offset size type name`, an unknown offset as `?`, a stated one with `!`.
    """
    rows = [f"{'?' if m.offset is None else format(m.offset, 'x')}{'!' if m.said else ''} {m.size:x} {m.name} {UNNAMED.sub('unnamed', m.type)}" for m in copy.members]
    return "\n".join([("v" if copy.virtuals else "-"), *rows])


def unpack(text: str) -> list[layouts.Member]:
    """
    The members `pack` wrote.
    """
    found = []
    for row in text.split("\n")[1:]:
        offset, size, name, kind = row.split(" ", 3)
        found.append(layouts.Member(None if offset[0] == "?" else int(offset.rstrip("!"), 16), int(size, 16), kind, name, offset.endswith("!")))
    return found


def names_of(address: int) -> list[tuple[str, str, str, int]]:
    """
    Every name an address has: the name, `own`, `reference` or `comment`, its origin's kind, and how many use it.
    """
    database = connect()
    own = database.execute("select name, 'own', kind, 1 from function where address = ?", (address,)).fetchall()
    others = database.execute("select name, how, kind, uses from other_name where address = ? order by uses desc", (address,)).fetchall()
    return [row for row in own + others if names.is_name(row[0])]


def best_name(address: int) -> str:
    """
    The name to print for an address, empty when it has none.
    """
    found = names_of(address)
    return found[0][0] if found else ""


def by_class(bare: str) -> dict[str, list[tuple]]:
    """
    A class's declarations by their full name: layout, size, bases, place, line and note of each.
    """
    found = defaultdict(list)
    query = "select class, members, size, bases, place, line, note from copy join layout on layout.id = copy.layout where bare = ?"
    for name, *row in connect().execute(query, (bare,)):
        found[name].append(tuple(row))
    return dict(found)
