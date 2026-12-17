# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        answered.py
Description: a library's entry the port answers by hand, known by its convention where the library's own
             machine code cannot be followed
Version:     0.1.0
Created:     17-12-2026
Modified:    17-12-2026
Author:      Sebastian Toyos

A port replaces a game's libraries at the API the game calls: each entry something outside
the library reaches is answered by host code, and the library's own code no longer runs. recompiled.py still
reads what a call of such an entry does from the library's machine code, which is right while that code is
what the call reaches, and says nothing once the port's answer is. Where that machine code cannot be followed
(Bink's BinkOpen, "a pop where ESP is not known", deep in its file reading; BinkClose and BinkCopyToBuffer,
through what they call), the call is not known, the game's function that makes it stays out of the C, and so
does every function that calls that one, up to the entries: on Robotech, the movie player, the main menu and
the game's start, 18 entries.

So an entry the port answers by hand, whose machine code is not known, is known by its convention instead, as
the game's compiler called it: a function of the library's API with every argument pushed, which drops them
itself ("ret N", the stdcall convention: N bytes, N / 4 words), hands back EAX and changes EAX, ECX and EDX, and
reads no register as the caller left it. A "ret" that drops nothing does not say how many words the function
takes, and one whose returns drop different counts says nothing: those stay as the machine code has them.
A wrapped entry (the port's code before the library's, which still runs) is not answered: its machine code
stands.
"""
from . import disassembler as dis
from . import recompiled


def stdcall_drops(program, entry):
    """The bytes every return of 'entry' drops ("ret N"), when they all drop the same and more than none; None
    otherwise."""
    if entry not in program.functions:
        return None
    drops = {instruction.operands[0].imm if instruction.operands else 0
             for instruction in program.function(entry).instructions.values()
             if instruction.flow == dis.FLOW_RETURN}
    if len(drops) != 1:
        return None
    found = drops.pop()
    return found if found > 0 and found % 4 == 0 else None


def contract(drops):
    """The recompiled.Summary of a stdcall entry that drops 'drops' bytes of arguments."""
    return recompiled.Summary(frozenset(), recompiled.UNSEEN_CALLS_WRITE, recompiled.UNSEEN_CALLS_WRITE,
                              drops // 4, drops, why="answered by the port, by its convention")


def contracts(program, entries):
    """{entry: its Summary by its convention} of the library entries the port answers by hand ('entries'),
    for the ones that say their convention (stdcall_drops). recompiled.Summaries takes one where the entry's
    machine code is not known (Summaries.answered)."""
    found = {}
    for entry in entries:
        drops = stdcall_drops(program, entry)
        if drops is not None:
            found[entry] = contract(drops)
    return found
