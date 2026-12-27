"""Names for Address Library IDs: from the public symbols of the 1.11.221 debug PDB, and hints from a list for 1.11.240."""

import re
import struct
from collections import defaultdict
from pathlib import Path

from tools.LibxseSync.trees import ROOT, SourceError, source_path

# the only version whose addresses the PDB's are; an ID keeps its meaning across 1.11.x
VERSION = "1.11.221"
LIBRARY = ROOT / "inputs" / "addresslib" / "version-1-11-221-0.bin"
SYMBOLS = "scripts/commonlibf4/refs/f4_221_pdb_publics.txt"
PUBLIC = re.compile(r"^\s*public \[0x([0-9a-fA-F]+)\] (.+?)\s*$", re.M)
# a list for 1.11.240 by an unknown author: hints only, never read by default (docs/sources.md)
HINT_SOURCE = "name_list_240"
HINT_SYMBOLS = "f4_240_pdb_publics.txt"


def read_address_library(path: Path) -> dict[int, int]:
    """
    A flat Address Library file's IDs with their offsets: a count, then pairs of 64-bit values.
    """
    if not path.is_file():
        raise SourceError(f"{path} does not exist: run tools/setup_inputs.py")
    data = path.read_bytes()
    (count,) = struct.unpack_from("<Q", data)
    return dict(struct.iter_unpack("<QQ", data[8 : 8 + count * 16]))


def names_by_address(path: Path) -> dict[int, str]:
    """
    Each address a list of public symbols names, with its name and parameter types. Several names on one are joined.
    """
    names = defaultdict(list)
    for address, name in PUBLIC.findall(path.read_text(encoding="utf-8")):
        names[int(address, 16)].append(name)
    return {address: " / ".join(found) for address, found in names.items()}


def names_by_id() -> dict[int, str]:
    """
    Each ID the 1.11.221 PDB names, with its name and parameter types.
    """
    names = names_by_address(source_path("bethesda_ghidra_scripts") / SYMBOLS)
    return {number: names[offset] for number, offset in read_address_library(LIBRARY).items() if offset in names}


def hints_by_address() -> dict[int, str]:
    """
    Each 1.11.240 address the hint list names. Such a name proves nothing: the exe has to agree.
    """
    path = source_path(HINT_SOURCE) / HINT_SYMBOLS
    if not path.is_file():
        raise SourceError(f"{path} does not exist: run tools/setup_inputs.py")
    return names_by_address(path)
