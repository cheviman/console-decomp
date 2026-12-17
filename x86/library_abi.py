# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        library_abi.py
Description: a call of the libraries' code as the game's compiler made it: the registers it hands by their
             convention, and EAX, ECX and EDX changed by it
Version:     0.1.0
Created:     17-12-2026
Modified:    17-12-2026
Author:      Sebastian Toyos

The game's compiler never saw the code of the libraries the game is linked with (the XDK's C runtime,
Direct3D, DirectSound and XAPI; Bink): they came compiled. It called each of their functions by its
convention, and took a call as code it cannot see does: EAX, ECX and EDX changed, none of them read after the
call for what it held before (EAX, or EDX:EAX, read for what the function hands back). recompiled.py reads
what a function does from its machine code, and that says more than the game's code ever counted on:

  - registers it reads as the caller left them that its convention does not hand it. crt_free and
    crt_calloc read the high parts of EDX, deep in what they call (the heap's and the kernel's code), and
    IDirectSoundBuffer_SetBufferData, a stdcall function, reads EDX whole: the data flow took EDX for one of
    their parameters, and the caller handed it in (g_edx = edx), its own callers too, up to the entries
    (CameraFree's EDX, through PlayerViewDestroy's): a value of the caller's that no code of the game puts
    there for the call;
  - registers it leaves as they were on some way and writes on another: the data flow took the caller's
    value to go through the call (edx = g_edx after it), where the compiler had nothing it meant to keep.

So a call of a library's function hands it in EAX, ECX and EDX only what its convention takes, where the
convention is known: the C runtime's functions the game calls by name and XAPI's take none (cdecl and
stdcall, their arguments all pushed); the XDK's functions XbSymbolDatabase knows (symbols/xdk_symbols.json),
the registers it lists (D3DDevice_SetRenderState_Simple, fastcall: ECX and EDX). Of the others (one the
database does not know, and one that reads EAX as it starts, a helper of the compiler's) the machine code's
say stands. And of EAX, ECX and EDX, a part it writes on some way it writes on every way, as a call through a
pointer does for the same reason (recompiled.UNSEEN_CALLS_WRITE); a part it never writes stays the caller's,
with nothing of it going through the call in the C. The C runtime's
helpers the compiler calls with a contract of their own (x87.HELPERS, recompiled.CONTRACTS: _ftol2 and the
x87's) keep their own summaries.
"""
import json
import os

from . import recompiled, x87
from .profile import EAX, ECX, EDX

LIBRARIES = ("xdk/", "bink/")       # the files of symbols.txt the libraries' functions are in
SCRATCH = (EAX, ECX, EDX)           # the registers a call of code the compiler cannot see may change
CHANGED = recompiled.UNSEEN_CALLS_WRITE     # (every part of them)
NO_REGISTERS = ("crt_", "xapi_")    # the C runtime's and XAPI's: cdecl and stdcall, nothing in a register
REGISTER_PARAMS = {"ecx": ECX, "cl": ECX, "edx": EDX, "dl": EDX, "eax": EAX}


def is_library(entry, subject, name):
    """Whether 'entry' is a function of the libraries' that the game calls by its convention: in a file of
    theirs ('subject' gives an entry's file), and no helper of the compiler's with a contract of its own."""
    return subject(entry).startswith(LIBRARIES) and name not in x87.HELPERS and name not in recompiled.CONTRACTS


def conventions(path):
    """{entry: the registers of SCRATCH its convention takes} of the functions XbSymbolDatabase knows
    (symbols/xdk_symbols.json: each parameter "psh NAME", pushed, or "ecx NAME"...); a function with a
    parameter in any other place is left out (not known)."""
    if not os.path.exists(path):
        return {}
    found = {}
    for item in json.load(open(path, encoding="utf-8")):
        if item.get("kind") != "function":
            continue
        taken = set()
        for parameter in item.get("params", ()):
            where = parameter.split()[0]
            if where in REGISTER_PARAMS:
                taken.add(REGISTER_PARAMS[where])
            elif where != "psh":
                taken = None
                break
        if taken is not None:
            found[int(item["address"], 16)] = frozenset(taken)
    return found


def takes(entry, name, known):
    """The registers of SCRATCH a library's function takes by its convention ('known': conventions()); None
    where it is not known."""
    if name.startswith(NO_REGISTERS):
        return frozenset()
    return known.get(entry)


def as_compiled(summary, taken):
    """The recompiled.Summary of a library's function as the game's compiler took it: of EAX, ECX and EDX, the
    parts of the registers 'taken' (its convention's; None, not known: the machine code's inputs) are its inputs,
    and the parts its machine code writes on some way it writes on every way."""
    if any(part[0] == EAX for part in summary.inputs):
        taken = None    # (one that reads EAX as it starts is a helper of the compiler's with a contract of its own:
                        # _allshl, _aullshr, _chkstk; their machine code says what they take)
    inputs = summary.inputs if taken is None else \
        frozenset(part for part in summary.inputs if part[0] not in SCRATCH or part[0] in taken)
    found = recompiled.Summary(inputs, summary.writes, summary.always | (summary.writes & CHANGED),
                               summary.arguments, summary.drops, summary.escapes, summary.known, summary.why)
    found.addressed = summary.addressed
    return found
