# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        __init__.py
Description: the x86 frontend of the decompiler: a game's 32-bit x86 code decoded and lifted to the IR of
             arcade-decomp's decompiler (the game's tools/core)
Version:     0.3.0
Created:     26-10-2026
Modified:    30-11-2026
Author:      Sebastian Toyos

Written in robotech-decomp (Robotech: Battlecry, Xbox), its tools/x86, and moved here on 30-11-2026 for
the next game: the C it writes for that game is the same, byte for byte.

disassembler.py decodes the game's functions (the ones xboxrecomp's disassembler found,
analysis/disasm/functions.json) with Capstone; lift.py turns each instruction into IR statements, x87.py
the x87's; function.py makes each function a graph of IR blocks, as arcade-decomp's z80 does for the Z80.
profile.py tells the decompiler's passes about the processor (decompiler/cpu.py). arguments.py passes the
stack's arguments in registers; emit.py writes the C; recompiled.py says what a function left recompiled
reads, writes and takes, for the decompiled C that calls it. driver.py is what a game's decompile.py is
built from that is no game's.

A game has arcade-decomp's root (tools/core) and this repository's (tools/console) on sys.path and
imports the package as x86; the program read is the game's analysis/ as xboxrecomp's pipeline leaves it
(disassembler.py's paths, from where this file is: tools/console/x86 of the game's repository).
"""
