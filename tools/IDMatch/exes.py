"""The four exes with their Address Libraries and functions, and what names their data: strings, RTTI and IDs."""

import functools
import re
import struct
from bisect import bisect_right
from collections import defaultdict
from dataclasses import dataclass, field

from tools.LibxseSync.pdb import read_address_library
from tools.LibxseSync.trees import ROOT
from tools.ModREIndex.engine import read_vr_ids
from tools.ModREIndex.image import IMAGE_BASE, Image, demangle
from tools.IDMatch.functions import Function, read_functions

EXES = {"og": "Fallout4-1.10.163.exe", "ng": "Fallout4-1.10.984.exe", "ae": "Fallout4-1.11.240.exe", "vr": "Fallout4VR-1.2.72.exe"}
LIBRARIES = {"og": "version-1-10-163-0.bin", "ng": "version-1-10-984-0.bin", "ae": "version-1-11-240-0.bin"}


@dataclass
class Exe:
    """
    One exe. `ids` is its Address Library, `names` its data that has a name of its own: a string, a vtable, an RTTI
    type, a setting. Equal names are the same thing in every exe. `labels` also has the names several things share.
    """

    name: str
    image: Image
    ids: dict[int, int]
    functions: dict[int, Function]
    names: dict[int, str] = field(default_factory=dict)
    labels: dict[int, str] = field(default_factory=dict)
    vtables: dict[str, list[int]] = field(default_factory=dict)

    def __post_init__(self):
        self.order = sorted(self.functions)
        self.by_address: dict[int, int] = {}
        for number, rva in self.ids.items():
            # the lowest ID of an address is the one the libraries have kept longest
            if rva not in self.by_address or number < self.by_address[rva]:
                self.by_address[rva] = number
        self.callers: dict[int, list[int]] = defaultdict(list)
        for start, function in self.functions.items():
            for callee in dict.fromkeys(function.calls[1::2]):
                self.callers[callee].append(start)

    def at(self, number: int) -> int | None:
        """
        The address of an ID, None when the exe's library doesn't have it.
        """
        return self.ids.get(number)

    def index(self, start: int) -> int:
        """
        A function's place in address order.
        """
        return bisect_right(self.order, start) - 1

    @functools.cached_property
    def readers(self) -> dict[int, list[int]]:
        """
        The functions that read each data address.
        """
        found = defaultdict(list)
        for start, function in self.functions.items():
            for address in dict.fromkeys(function.reads[1::2]):
                found[address].append(start)
        return found


def string_at(image: Image, rva: int) -> str:
    """
    The C string at an address, when it reads like text of six characters or more.
    """
    at = image.file_offset(rva)
    if at is None:
        return ""
    end = image.data.find(b"\0", at, at + 400)
    text = image.data[at:end] if end - at >= 6 else b""
    return text.decode("ascii") if text and all(32 <= byte < 127 or byte in (9, 10, 13) for byte in text) else ""


def read_vtables(image: Image) -> dict[int, tuple[str, int]]:
    """
    Every vtable with RTTI: its address, its name (class, offset of the subobject it is for), and its slot count.
    """
    name, rva, size, raw, raw_size = next(section for section in image.sections if section[0] == ".rdata")
    data = image.data[raw : raw + raw_size]
    names = {}
    for at in range(0, len(data) - 24, 4):
        if data[at : at + 4] == b"\1\0\0\0":
            _, offset, displacement, descriptor, _, itself = struct.unpack_from("<IIIIII", data, at)
            if itself == rva + at and (where := image.file_offset(descriptor + 16)):
                mangled = image.data[where : image.data.index(b"\0", where)].decode("latin1")
                mangled = re.sub(r"\?A0x[0-9a-fA-F]+@", "?A0x@", mangled)
                names[IMAGE_BASE + itself] = f"{demangle(mangled)}+{offset:#x}" + (f"/{displacement:#x}" if displacement else "")
    words = struct.unpack(f"<{len(data) // 8}Q", data[: len(data) // 8 * 8])
    text = next((start + IMAGE_BASE, start + IMAGE_BASE + length) for label, start, length, _, _ in image.sections if label == ".text")
    found, i = {}, 0
    while i < len(words):
        label = names.get(words[i])
        i += 1
        if label:
            first = i
            while i < len(words) and text[0] <= words[i] < text[1]:
                i += 1
            if i > first:
                found[rva + first * 8] = (label, i - first)
    return found


def read_settings(image: Image, vtables: dict[int, tuple[str, int]]) -> dict[int, str]:
    """
    The game's Setting objects by address, each with its name: a vtable, the value, and at 0x10 the name's pointer.
    """
    kinds = {struct.pack("<Q", rva + IMAGE_BASE) for rva, (label, _) in vtables.items() if label.startswith(("Setting+", "?$SettingT@"))}
    _, start, _, raw, size = next(section for section in image.sections if section[0] == ".data")
    found = {}
    for at in range(raw, raw + size - 0x18, 8):
        if image.data[at : at + 8] in kinds and (name := image.pointer(start + at - raw + 0x10)):
            found[start + at - raw] = string_at(image, name)
    return {rva: name for rva, name in found.items() if name}


def read_types(image: Image) -> dict[int, str]:
    """
    The RTTI type descriptors by address, each with its class. Every one starts with type_info's vtable.
    """
    anchor = image.data.find(b".?AVtype_info@@\0")
    kind = image.data[anchor - 0x10 : anchor - 8]
    _, start, _, raw, size = next(section for section in image.sections if section[0] == ".data")
    found, at = {}, image.data.find(kind, raw, raw + size)
    while at >= 0:
        if image.data[at + 0x10 : at + 0x11] == b".":
            name = image.data[at + 0x10 : image.data.index(b"\0", at + 0x10)].decode("latin1")
            found[start + at - raw] = re.sub(r"\?A0x[0-9a-fA-F]+@", "?A0x@", name)
        at = image.data.find(kind, at + 8, raw + size)
    return found


def load(name: str) -> Exe:
    """
    One of EXES with everything a match needs, from inputs/ and the cache.
    """
    path = ROOT / "inputs" / "exe" / EXES[name]
    image = Image(path)
    ids = read_address_library(ROOT / "inputs" / "addresslib" / LIBRARIES[name]) if name in LIBRARIES else read_vr_ids()
    exe = Exe(name, image, ids, read_functions(path, image, set(ids.values())))
    labels = defaultdict(list)
    vtables = read_vtables(image)
    for rva, (label, slots) in vtables.items():
        labels[f"vtable {label}"].append((rva, slots))
    for rva, label in read_settings(image, vtables).items():
        labels[f"setting {label}"].append((rva, 0))
    for rva, label in read_types(image).items():
        labels[f"type {label}"].append((rva, 0))
    for label, there in labels.items():
        exe.labels.update((rva, label) for rva, _ in there)
        if len(there) == 1:
            exe.names[there[0][0]] = label
            if there[0][1]:
                exe.vtables[label] = list(there[0])
    for rva in exe.readers:
        if rva not in exe.names and (text := string_at(image, rva)):
            exe.names[rva] = f"string {text}"
    return exe
