# Ghidra, for reading

Ghidra is a reading aid here, run headless: its C never goes into the build. The game's own decompiler
writes the C the port is built from, checked frame by frame; Ghidra gives C for the functions that
decompiler does not lift yet, and a second reading of the ones it does. In the first game that was 2,200
functions more, and 48 of the 65 words of one record of the game's had a reader in Ghidra's C against 35 in
the project's own.

## Setting it up

No XBE loader is needed. `ghidra/prepare.py`, run from the game's repository, writes the XBE's sections as
one flat image at their addresses and the list of function starts and names known so far, and prints the
two commands that follow:

- the import and the analysis, once: `BinaryLoader` at the image's base address, `x86:LE:32:default`, the
  `windows` compiler spec, with `XboxSeed.java` as a pre-script. It marks every function start of the
  project's disassembly and every name before the analysis runs, so that Ghidra's functions are the
  project's;
- `XboxDecompileAll.java` as a post-script, which writes the C of every function to one file, each after a
  line `// ==== ADDRESS NAME`. One file is what makes it useful: it is searched, not browsed.

The first game: 6,598 functions, one not decompiled; the import and the analysis took 32 seconds, with
Ghidra 12.2 and a JDK of 25 or newer.

`XboxDecompile.java` writes only the functions at the addresses given; `show.py` prints functions out of
the one file (`-g TEXT` for the lines with a text).

## What has to be turned off

Ghidra takes functions that hand their results back in registers for functions that never return, and
ends their callers at the call: a dozen of the first game's most called functions were cut that way.
`XboxSeed.java` turns the analysis of non-returning functions off before it runs, and
`XboxDecompileAll.java` clears the mark from every function before decompiling. No function of a game is
known not to return until it is read.

## Giving it what the project knows

`XboxTypes.java`, a post-script, takes a file the game writes from its own symbols (`types.txt`: the
structures and their fields, the variables' types at their addresses, and the registers and stack
arguments each function takes, which the game's decompiler has worked out from the machine code). Run
again after each round of names. What it changed in Ghidra's C of the first game, with 19 structures, 538
variables and 1,607 functions that take a register: a field written by its name 461 to 5,699 times,
`unaff_` registers 14,432 to 10,263, `in_E..` registers 5,305 to 2,420, addresses left as `DAT_` 50,876 to
44,825. The registers are the large part: MSVC passes arguments in registers to functions it can see all
the callers of, and Ghidra cannot know which.

## Reading a record with it

A game's objects often start with a pointer to their type's record, a table of constants or of pointers
to them, and the shared code reaches a constant as `*(float *)*(int *)(*object + 0x68)`. `readers.py`
lists, from the one file, the functions that read at each offset of what a first word points at, and which
of them the game's decompiler does not have yet; `through.py` does the same one pointer further, for a
record a word of that record points at. A field is then named from every function that reads it, read
together, instead of from the first one found.

## What it is not for

- Its C does not run and is not compared with anything: a name or a field read from it is checked in the
  machine code or in the project's own C before it goes into the symbols.
- It does not find the functions: the project's disassembly does, with the starts the game's own runs add
  (the targets of its calls through pointers). Ghidra is seeded with them.
