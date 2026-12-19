"""A few lines of a layout dump, and made-up exes whose functions are given as what they do."""

from tools.VRLayoutCheck.flow import Flow

DUMP = """layouts.cpp

class RE::Base\tsize(16):
\t+---
 0\t| {vfptr}
 8\t| refCount
  \t| <alignment member> (size=4)
\t+---

RE::Base::$vftable@:
\t| &Base_meta
\t|  0
 0\t| &RE::Base::{dtor}
 1\t| &RE::Base::Update

RE::Base::{dtor} this adjustor: 0

class RE::Menu\tsize(48):
\t+---
 0\t| +--- (base class RE::Base)
 0\t| | {vfptr}
 8\t| | refCount
  \t| | <alignment member> (size=4)
\t| +---
16\t| +--- (base class RE::Sink<struct RE::Event>)
16\t| | {vfptr}
\t| +---
24\t| NiTransform local
40.\t| open (bitstart=0,nbits=1)
40.\t| shown (bitstart=1,nbits=1)
  \t| <alignment member> (size=3)
44\t| depth
\t+---

RE::Menu::$vftable@Base@:
\t| &Menu_meta
\t|  0
 0\t| &RE::Menu::{dtor}
 1\t| &RE::Menu::Update

RE::Menu::$vftable@Sink<struct RE::Event>@:
\t| -16
 0\t| &thunk: this-=16; goto RE::Menu::{dtor}

class std::other\tsize(8):
\t+---
 0\t| x
\t+---
"""


def flow(start: int, accesses=(), calls=(), tables=()) -> Flow:
    """
    A function by what it does: (argument, offset, width, "r" or "w", instruction), and so on as Flow has them.
    """
    return Flow(start, list(accesses), list(calls), list(tables))
