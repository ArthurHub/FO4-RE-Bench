"""Cuts a source file into its functions' blocks, and finds a function in one with the note that says where its name is from."""

import re
from dataclasses import dataclass

from tools.DecompIndex.names import PLACEHOLDER

MARK = re.compile(r"^// @f4 0x([0-9a-f]+)[^\n]*\n", re.M)
NOTE = re.compile(r"//+\s*src:\s*([^\n]*)")
# the name of a function that is called by its address, in a comment on its declaration or behind it
ABOVE = re.compile(r"^[ \t]*// *(?!src:)(~?[A-Za-z_][\w:~<>, *]*?)[ \t]*(?:\([^\n]*?\))?[ \t]*(?:// *src:([^\n]*))?\n[^\n/;{]*\b(?:FUN|DAT)_(1[0-9a-f]{8})\b", re.M)
BEHIND = re.compile(r"\b(?:FUN|DAT)_(1[0-9a-f]{8})\b[^\n;{]*;[ \t]*// *(~?[A-Za-z_]\w*(?:<[^\n]*?>)?(?:::~?\w+)+)([^\n]*)")


@dataclass
class Block:
    """
    One function's part of a file, with the types it declares for itself. A file without marks is one block.
    """

    address: int
    text: str
    line: int


def split(text: str, address: int = 0) -> list[Block]:
    """
    The blocks of a file; the whole file as the block of `address` when it has no marks.
    """
    marks = list(MARK.finditer(text))
    if not marks:
        return [Block(address, text, 1)]
    ends = [mark.start() for mark in marks[1:]] + [len(text)]
    return [Block(int(mark[1], 16), text[mark.end() : end], text.count("\n", 0, mark.end()) + 1) for mark, end in zip(marks, ends)]


def note_above(text: str, at: int) -> str:
    """
    The origin note in the comment lines right above a place, or at the end of its own line; empty when there is none.
    """
    start = text.rfind("\n", 0, at) + 1
    end = text.find("\n", at)
    own = NOTE.search(text, start, end if end >= 0 else len(text))
    found = own[1] if own else ""
    while start > 0 and not found:
        before = text.rfind("\n", 0, start - 1) + 1
        line = text[before : start - 1].strip()
        if not line.startswith(("//", "template", "*", "/*")):
            break
        if match := NOTE.search(line):
            found = match[1]
        start = before
    return found.strip()


def definition(text: str, name: str) -> int | None:
    """
    Where a function is defined in its block: the last place its bare name stands before a parameter list and a body.
    """
    pattern = re.compile(rf"(?<!\w){re.escape(name)}\s*(?:<[^;{{}}]*?>)?\s*\(")
    found = None
    for match in pattern.finditer(text):
        depth, i = 0, match.end() - 1
        while i < len(text):
            depth += (text[i] == "(") - (text[i] == ")")
            i += 1
            if depth == 0:
                break
        behind = re.match(r"\s*(?:const\b|throw\s*\(\s*\)|override\b|//[^\n]*\n|\s)*(\{|:(?!:))", text[i : i + 400])
        if behind:
            found = match.start()
    return found


def origin(block: Block, name: str) -> str:
    """
    The note that says where a function's name is from: the one right above its definition, else one of the block that
    gives the function's address, else the block's only one. Empty when no note is clearly about the function.
    """
    at = definition(block.text, name)
    if at is not None and (found := note_above(block.text, at)):
        return found
    notes = [match[1].strip() for match in NOTE.finditer(block.text)]
    own = f"{block.address:x}"
    if about := [note for note in notes if own in note.lower()]:
        return about[-1]
    return notes[0] if len(notes) == 1 and (at is None or PLACEHOLDER.search(name)) else ""


def called_by_address(text: str) -> list[tuple[int, str, str]]:
    """
    The names that comments give to functions and data the code calls by their address, each with its note.
    """
    found = [(int(match[3], 16), match[1].strip(), (match[2] or "").strip()) for match in ABOVE.finditer(text) if "::" in match[1]]
    return found + [(int(match[1], 16), match[2], match[3].partition("src:")[2].strip()) for match in BEHIND.finditer(text)]
