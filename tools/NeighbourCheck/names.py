"""What an exe itself calls an address: the name in a setting, a type or a vtable, and the class whose code uses it."""

import re

from tools.Disasm.reader import Code
from tools.IDMatch.exes import Exe

# an initializer that registers one NiRTTI object, or one that makes one singleton, is no longer than this
INITIALIZER = 40


def text_at(exe: Exe, rva: int) -> str:
    """
    The C string at an address, however short.
    """
    at = exe.image.file_offset(rva)
    if at is None:
        return ""
    data = exe.image.data[at : exe.image.data.find(b"\0", at, at + 200)]
    return data.decode("latin1") if data and all(32 <= byte < 127 for byte in data) else ""


def bare(name: str) -> str:
    """
    A class name without what headers and exes write differently.
    """
    return re.sub(r"[^a-z0-9]", "", name.lower())


def of_table(name: str, vr: Exe, address: int, flat: Exe | None, there: int | None) -> tuple[str, str]:
    """
    Judges an entry of the generated tables: a type or a vtable must have the same name in both exes, an NiRTTI object
    the name its initializer gives it.
    """
    if name.startswith("NiRTTI::"):
        wanted, given = bare(name.partition("::")[2]), set()
        # GetRTTI, slot 2 of every NiObject's vtable, is `lea rax, [the object]; ret`
        for label, (rva, count) in vr.vtables.items():
            getter = vr.functions.get(vr.image.pointer(rva + 0x10)) if count > 2 else None
            if getter and len(getter.code) == 2 and list(getter.reads[1::2]) == [address]:
                given.add(bare(label.removeprefix("vtable ").partition("+")[0]))
        for start in vr.readers.get(address, ()):
            function = vr.functions[start]
            if len(function.code) <= INITIALIZER:
                given |= {bare(text) for data in function.reads[1::2] if (text := text_at(vr, data))}
        if wanted in given:
            return "confirmed", ""
        return ("wrong", f"the exe names it {', '.join(sorted(given)[:4])}") if given else ("open", "nothing names it")
    here = vr.labels.get(address)
    other = flat.labels.get(there) if flat and there is not None else None
    if here is None:
        return "wrong", "no type or vtable is there"
    if other is None:
        # flat has none, or one without a name: the entry's own name has to do
        said = bare(re.sub(r"^(?:vtable|type) (?:\.\?A[VU])?|\+0x\w+$", "", here))
        parts = [bare(part) for part in name.partition("::")[2].split("__") if part]
        return ("confirmed", "") if all(part in said for part in parts) else ("open", f"VR has {here}")
    return ("confirmed", "") if here == other else ("wrong", f"VR has {here}, 1.10.163 {other}")


def of_setting_value(name: str, vr: Exe, address: int) -> tuple[str, str]:
    """
    Judges an accessor of a setting by the setting's name without its type letter and section: GetSunUpdateThreshold is
    fSunUpdateThreshold:Display.
    """
    here = vr.labels[address].removeprefix("setting ")
    wanted = bare(re.sub(r"^(?:Get|Set)", "", name.rpartition("::")[2]))
    known = bare(here.partition(":")[0][1:])
    return ("confirmed", "") if wanted in known or known in wanted else ("open", f"the setting there is {here}")


def of_setting(wanted: str, vr: Exe, address: int) -> tuple[str, str]:
    """
    Judges a setting that VR alone has by the name in the Setting object.
    """
    here = vr.labels.get(address, "").removeprefix("setting ")
    return ("confirmed", "") if here == wanted else ("wrong", f"the setting there is {here or 'none'}, not {wanted}")


def classes_around(vr: Exe, code: Code, address: int) -> set[str]:
    """
    The classes whose vtables are stored by the functions that write a global: what a singleton's constructor and
    destructor say about it.
    """
    found = set()
    for start in vr.readers.get(address, ()):
        if any(i.data == address and re.match(r"(?:mov|lock|and)\w* (?:cmpxchg )?qword ptr \[rip", i.text()) for i in code.function(start)):
            found |= {label.removeprefix("vtable ") for data in vr.functions[start].reads[1::2] if (label := vr.labels.get(data, "")).startswith("vtable ")}
    return found


def of_singleton(name: str, kind: str, vr: Exe, code: Code, address: int) -> tuple[str, str]:
    """
    Judges a global that VR alone has by the class of what is stored there: its own, or for an event source the event.
    """
    if vr.labels.get(address, "").startswith("setting "):
        return of_setting_value(name, vr, address)
    if address in vr.functions:
        return "open", "a function only VR has"
    owner = name.rpartition("::")[0]
    wanted = {bare(owner.rpartition("::")[2]), bare(re.sub(r"[*&\s]", "", kind))} - {"", "eventsourcet"}
    around = classes_around(vr, code, address)
    if any(word in bare(label) for word in wanted for label in around):
        # a function that sets up many singletons says nothing about which is which
        beside = [classes_around(vr, code, at) for at in (address - 8, address + 8)]
        if not any(word in bare(label) for word in wanted for some in beside for label in some):
            return "confirmed", ""
        return "open", "the globals beside it are written beside the same class"
    return "open", f"written beside {', '.join(sorted(around)[:4]) or 'no vtable'}"
