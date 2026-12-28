"""Holds the declared sites against the bytes of each exe."""

import struct
from collections import Counter
from dataclasses import dataclass, field

from tools.IDMatch.exes import EXES, LIBRARIES
from tools.LibxseSync import pdb
from tools.LibxseSync.trees import ROOT
from tools.ModREIndex.image import Image
from tools.SiteCheck.sites import Site

VERSIONS = {"og": "1.10.163", "ng": "1.10.984", "ae": "1.11.240", "vr": "VR 1.2.72"}
CALL, JUMP, INT3 = 0xE8, 0xE9, 0xCC


@dataclass
class Game:
    """
    One exe with its Address Library. VR has none here: a site names its VR places by address.
    """

    name: str
    image: Image
    ids: dict[int, int] = field(default_factory=dict)

    def address(self, value: int) -> int | None:
        """
        The address a function's value names, None when the Address Library doesn't have the ID.
        """
        return value if self.name == "vr" else self.ids.get(value)

    def bytes_at(self, address: int, size: int) -> bytes:
        """
        The bytes at an address, fewer or none where the file has none.
        """
        at = self.image.file_offset(address)
        return b"" if at is None else self.image.data[at : at + size]


@dataclass
class Verdict:
    """
    A site on one exe. `state` is passed, failed, or absent: the declaration says that this version has no such site.
    """

    site: Site
    runtime: str
    state: str
    address: int | None = None
    problems: list[str] = field(default_factory=list)


def load(name: str) -> Game:
    """
    One of the exes of inputs/ with the IDs of its version.
    """
    ids = pdb.read_address_library(ROOT / "inputs" / "addresslib" / LIBRARIES[name]) if name in LIBRARIES else {}
    return Game(name, Image(ROOT / "inputs" / "exe" / EXES[name]), ids)


def where(value: int, runtime: str) -> str:
    """
    A function's value as the headers write it.
    """
    return f"{value:#x}" if runtime == "vr" else f"ID {value}"


def leftovers(site: Site, runtime: str) -> list[str]:
    """
    What a declaration states of a version it says has no such site: one of the two is wrong. A callee is no
    contradiction: the function it names can be there without this call of it.
    """
    stated = {"an offset": site.offset.get(runtime), "bytes": site.expected.get(runtime)}
    return [f"no function, but {what}" for what, value in stated.items() if value]


def wrong_call(site: Site, game: Game, address: int) -> list[str]:
    """
    What is wrong with a call site: it has to be a `call rel32` to its callee, as its Verify() asks.
    """
    callee = site.target[game.name]
    if not callee:
        return ["no callee"]
    wanted = game.address(callee)
    if wanted is None:
        return [f"no ID {callee} of the callee"]
    code = game.bytes_at(address, 5)
    if len(code) < 5 or code[0] not in (CALL, JUMP):
        return [f"no call: {code.hex(' ').upper() or 'nothing there'}, stated a call of {where(callee, game.name)} at {wanted:#x}"]
    target = address + 5 + struct.unpack_from("<i", code, 1)[0]
    if target != wanted:
        return [f"{code.hex(' ').upper()} goes to {target:#x}, stated {where(callee, game.name)} at {wanted:#x}"]
    return [f"{code.hex(' ').upper()} is a jump to the callee: Verify() takes only a call"] if code[0] == JUMP else []


def wrong_bytes(site: Site, game: Game, address: int) -> list[str]:
    """
    What is wrong with a patch site: its bytes have to be there, and its int3 bytes where it says they are.
    """
    expected, padding = site.expected[game.name], site.padding
    problems = []
    if not expected:
        problems.append("no bytes stated")
    elif (there := game.bytes_at(address, len(expected))) != expected:
        problems.append(f"{there.hex(' ').upper() or 'nothing there'}, stated {expected.hex(' ').upper()}")
    if padding:
        back = site.back.get(game.name, 0)
        there = game.bytes_at(address - back, padding)
        if not back:
            problems.append(f"{padding} bytes of padding, but not where")
        elif there != bytes([INT3]) * padding:
            problems.append(f"{there.hex(' ').upper()} at {address - back:#x}, stated {padding} bytes of int3")
    return problems


def judge(site: Site, game: Game) -> Verdict:
    """
    One site on one exe.
    """
    function = site.function.get(game.name, 0)
    if not function:
        problems = leftovers(site, game.name)
        return Verdict(site, game.name, "failed" if problems else "absent", None, problems)
    start = game.address(function)
    if start is None:
        return Verdict(site, game.name, "failed", None, [f"no ID {function} of the function"])
    address = start + site.offset[game.name]
    problems = wrong_call(site, game, address) if site.kind == "call" else wrong_bytes(site, game, address)
    return Verdict(site, game.name, "failed" if problems else "passed", address, problems)


def summary(verdicts: list[Verdict], runtimes: list[str]) -> list[str]:
    """
    A line per exe: the sites it has, how many hold, and how many it doesn't have.
    """
    lines = []
    for runtime in runtimes:
        count = Counter((item.site.kind, item.state) for item in verdicts if item.runtime == runtime)
        per = [f"{count[kind, 'passed']} of {count[kind, 'passed'] + count[kind, 'failed']} {name} sites hold, {count[kind, 'absent']} absent" for kind, name in (("call", "call"), ("patch", "patch"))]
        lines.append(f"{VERSIONS[runtime]}: {'; '.join(per)}")
    return lines


def failures(verdicts: list[Verdict]) -> list[str]:
    """
    A line per problem: the declaration, the version, the address and what is there.
    """
    return [
        f"{item.site.file}:{item.site.line} {item.site.name} on {VERSIONS[item.runtime]}{'' if item.address is None else f' at {item.address:#x}'}: {problem}"
        for item in verdicts
        for problem in item.problems
    ]
