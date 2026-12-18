"""Bethesda's own names for Address Library IDs, from the public symbols of the 1.11.221 debug PDB."""

import re
import struct
from collections import defaultdict
from pathlib import Path

from tools.LibxseSync.trees import ROOT, SourceError, source_path

# the only version whose addresses the PDB's are; an ID keeps its meaning across 1.11.x
VERSION = "1.11.221"
LIBRARY = ROOT / "inputs" / "addresslib" / "version-1-11-221-0.bin"
SYMBOLS = "scripts/commonlibf4/refs/f4_221_pdb_publics.txt"


def read_address_library(path: Path) -> dict[int, int]:
    """
    A flat Address Library file's IDs with their offsets: a count, then pairs of 64-bit values.
    """
    if not path.is_file():
        raise SourceError(f"{path} does not exist: run tools/setup_inputs.py")
    data = path.read_bytes()
    (count,) = struct.unpack_from("<Q", data)
    return dict(struct.iter_unpack("<QQ", data[8 : 8 + count * 16]))


def names_by_id() -> dict[int, str]:
    """
    Each ID the PDB names, with its name and parameter types. Several names on one address are joined.
    """
    names = defaultdict(list)
    text = (source_path("bethesda_ghidra_scripts") / SYMBOLS).read_text(encoding="utf-8")
    for address, name in re.findall(r"^\s*public \[0x([0-9a-fA-F]+)\] (.+?)\s*$", text, re.M):
        names[int(address, 16)].append(name)
    return {number: " / ".join(names[offset]) for number, offset in read_address_library(LIBRARY).items() if offset in names}
