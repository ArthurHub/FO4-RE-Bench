"""Builds libraries from source text for the tests."""

from tools.LibxseSync import compare
from tools.LibxseSync.trees import Tree


def side(**files: str) -> compare.Side:
    """
    A scanned library of the given files. A name's `__` is a `/` and it gets a `.h`: `RE__A` is `RE/A.h`.
    """
    return compare.load(Tree("test", "0" * 40, "2026-01-01", False, {name.replace("__", "/") + ".h": text for name, text in files.items()}))
