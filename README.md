# console-decomp

Tools to decompile console games into readable C that does exactly what the original does, checked frame by
frame against MAME's cores: what a console adds to [arcade-decomp](https://github.com/cheviman/arcade-decomp)
(the decompiler, the CPUs' frontends, the static analysis and MAME's CPU cores, which this builds on and does
not copy). A console is a board every one of its games shares, so its model in C, its reference tool and its
documentation live here once, not in each game.

Each game keeps arcade-decomp in its `tools/core/` and this repository in its `tools/console/` (git
submodules), and says which console it is. Nothing here is a game's: no ROM, no names, no data. First used by
[spinball-decomp](https://github.com/cheviman/spinball-decomp) (Sonic the Hedgehog Spinball, Mega Drive).

## What is here

- `megadrive/`: the Sega Mega Drive / Genesis (NTSC, the first models: no TMSS, two three-button pads).
  - `runtime/`: the console as the program sees it, in C (`md_runtime`): the 68000's and the Z80's memory
    maps, the work RAM, the I/O ports and the pads, the Z80's bus and reset, the VDP (ports, registers, the
    three kinds of DMA, the interrupts, the H/V counters, and its picture a line at a time), and the control
    scripts the tests run (`md/script.h`). Time is in master clocks, and the model counts the time the 68000
    loses to the console: a DMA stops it, a full FIFO makes it wait, the DRAM refresh and the Z80's accesses
    to its bus take cycles from it. The reader of the player's cartridge (`md_cartridge`, by the CRC32 the
    game gives) is for the tools that run the original code only. Frame timing (`md/frames.h`): the way the
    translated and the decompiled program run, instructions taking no time and the console moving on to its
    next frame where the program waits for it (the game's frame waits: the branches back of the loops that
    spin until an interrupt). The translation scaffold of a game's 68000 program (`md_translated_program`):
    the C a game's `tools/recompile.py` writes (arcade-decomp's `m68000/translate.py`) on the 68000's runtime
    (`m68000/`, `src/m68000.c`, TMNT's on the console's bus; the tasks' stacks, `host/tasks.h`), and its
    headless runner (`src/headless.c`, mdref's options and hashes).
  - `reference/`: `mdref`, the original program on MAME's 68000 core against the runtime's console, with
    MAME's Z80 and PSG and ymfm's YM2612 (`sound/mdsound.cpp`). Per frame: hashes of the state, the picture
    and the sound, at the console's pace or with frame timing (`--timing frames`, as the translated program
    runs); and over a run: the code executed (`--trace`, `--calls`), where computed jumps went
    (`--jumps`), the cartridge's bytes read as data by the 68000 and by the Z80 (`--rom-reads`,
    `--z80-rom-reads`), dumps of the memories, the picture as BMP and the sound as WAV, and the load: the
    game's main loop steps, the frames it loses and the 68000 cycles of each function (`--step`, `--idle`,
    `--steps`, `--profile`). `reference.cmake` builds it. `mame/` holds MAME 0.289's Mega Drive VDP
    (315-5313 and the 315-5124 it is built on), its PSG (SN76496) and its driver (megadriv.cpp), as the
    description of the console.
  - `docs/`: what the model is built on, where each figure comes from (Sega's manuals and bulletins, MAME,
    BlastEm), and what the manuals say that the model does not do (`references.md`).

- `ngp/`: the SNK Neo Geo Pocket Color (the colour console, with a cartridge of up to 2 MB: flash chip 0).
  - `runtime/`: the console's model in C, as far as it goes: the board (`ngp/machine.h`: ngp.cpp's memory
    map, I/O, clock, pad and power button, NVRAM and flash, with the cartridge read in place and the flash
    the program writes kept in 32 KB of RAM; the processors, the K2GE and the sound side are the host's,
    through hooks) and the K2GE (`ngp/k2ge.h`: a line at a time from the chip's 16 KB read in place, as
    MAME's pens, and a pen's colour as the registers and palettes give it); and what the console's tools
    share: the control scripts the tests run (`ngp/script.h`: the pad, Option and the power button, and
    pokes of the RAM), and the reader of the player's cartridge and BIOS (`ngp_cartridge`, the Mega Drive's
    reader); and the TLCS-900/H's operations (`ngp/tlcs900.h`, `src/tlcs900.c`: MAME's 900tbl.hxx in C,
    written by `tlcs900/port_ops.py`), which the program translated to C calls. The rest of the console's model
    comes next.
  - `reference/`: `ngpref`, the original program and the console's BIOS on MAME's TMP95C061 (`tlcs900/`),
    with MAME's Z80, T6W28 and the two DACs (`sound/ngpsound.cpp`) and MAME's K2GE
    (`video/k2gevideo.cpp`), wired as MAME's ngp.cpp wires them, without MAME's device framework: each on a
    stand-in for MAME's emu.h of its own, and all on the runtime's board. Time is the master clock (6.144 MHz, a dot of the screen), and the
    TMP95C061 and the Z80 run up to each of the console's events, as MAME's scheduler runs them. What MAME
    takes from the computer it runs on is fixed, so that runs repeat: the clock's date (`--rtc`) and the
    NVRAM (`--nvram`, `--save-nvram`: MAME's ngpc.nv). Per frame: hashes of the state, the picture and the
    sound; over a run: the code executed (`--trace`), where each JP or CALL through a register went
    (`--jumps`), the cartridge's bytes read as data (`--rom-reads`), every instruction disassembled (`--log`),
    every write (and read) of some bytes with its frame and PC (`--watch`),
    dumps of the memories, the picture as BMP and the sound as WAV. Beside MAME's K2GE the runtime's draws
    every line when MAME's does, and the run ends saying how many lines differed. `test_k2ge`
    (`video/test_k2ge.cpp`) checks the runtime's K2GE against MAME's on dumps of the chip's memory, each also
    with its planes swapped, in the K1GE-compatible mode, with a small window and with its sprites past the
    right edge. `test_flash` runs the board's flash and MAME's (`flash.hxx`, ngp.cpp's flash commands as
    they are) side by side on random command sequences, over cartridges of every size MAME takes. `mame/`
    holds MAME 0.289's ngp.cpp, K1GE/K2GE and T6W28, as the description of the console. `ngpref_translated`
    (built when the game gives `NGP_TRANSLATED`, the library of its translated program) runs that program beside
    MAME's core an instruction at a time (`--check-translated`, `translated.hxx`): every register, the cycles and
    every byte read and written, compared; and alone from the hand-over on (`--run-translated`): MAME's
    execute_run on the translation and the runtime's TMP95C061 devices, the rest of the console the reference's,
    so that its hashes are compared with `ngpref`'s frame by frame.
  - `docs/hardware.md`: the console as MAME 0.289 describes it, every fact cited to its file and line.
- `tlcs900/`: the Toshiba TLCS-900/H: MAME 0.289's core, its TMP95C061 and its disassembler (`mame/`), and the
  stand-in for MAME's emu.h they build on (`stub/`), unchanged but for one thing: the core's RDOP marks its
  instruction fetches, which go through the same space as its data (said in tlcs900.cpp's header). The
  frontend's instruction decoder (`disassembler.py`, Python): MAME's dasm900 ported on its own tables
  (`tables.py`, written from dasm900.cpp and tmp95c061.cpp entry for entry), its text and length MAME's exactly,
  with each instruction's operands (register, memory form, displacement, value) as the core computes them and its
  control flow. `ngp/reference/compare_tlcs900_with_mame.py` runs MAME's own (`oracle_tlcs900`) and diffs both at
  every offset of an image of every opcode after every form that leads to it, of the BIOS and of a cartridge;
  `tlcs900/test_disassembler.py` checks the structured fields MAME does not print. The translator's first step
  (`translate.py`): each instruction its C, MAME's decode worked out from its bytes at translate time
  (`stage.py`, from 900tbl.hxx's prepare_operands and prefix handlers and 900htbl.hxx's tables) and MAME's
  operation called (`ngp/runtime/src/tlcs900.c`), the same registers, flags, cycles and bus accesses as MAME's core;
  code the program copies into RAM goes in as overlays, each instruction run only where the RAM holds its bytes.
  The program's functions (`analysis.py`: from its entries, the vectors, the system calls and the targets of its
  jumps through a register) and their flow as C (`functions.py`: gotos, tail calls through a trampoline, calls
  checked where they come back, the calls a program leaves by moving its stack pointer unwound) on
  `ngp/program.h`, with frame timing (`ngp/frames.h`). The lift (`lift.py`) of every instruction to
  arcade-decomp's IR, MAME's semantics statement for statement, written as C by `emit_c.py` and checked against
  MAME's operation on random states (`lift_check.py`); `function.py` builds each function as the decompiler's
  graph of IR blocks.
- `x86/`: the decompiler's frontend for 32-bit x86 (Python, on arcade-decomp's `decompiler` and its IR):
  a game's functions decoded with Capstone (`disassembler.py`: their instructions, where each goes, their
  jump tables), lifted to IR (`lift.py`, and `x87.py` for the x87's stack of registers), made graphs of blocks
  with their stack's ins and outs (`function.py`), the processor as the decompiler's passes see it
  (`profile.py`), the stack's arguments passed as values and a function's frame of locals kept in memory
  where its addresses are handed on (`arguments.py`), what a function left recompiled reads, writes, takes
  and drops, read from its machine code (`recompiled.py`), the C writer (`emit.py`), and what a game's own
  `tools/decompile.py` is built from that is no game's (`driver.py`: the data flow over functions that call
  recompiled code, their summaries and signatures, the entries the recompiled code calls the decompiled C
  by). Written in robotech-decomp (Robotech: Battlecry) and moved here as it was: the C it writes for that
  game is the same byte for byte. It is the processor's, so it is beside `tlcs900/`, but the one program it
  reads so far is an Xbox game's as [xboxrecomp](https://github.com/sp00nznet/xboxrecomp)'s pipeline leaves
  it (the XBE, its sections and kernel table from `analysis/default_analysis.json`, the functions of
  `analysis/disasm/functions.json`), and the C it writes calls the recompiled code as xboxrecomp's runtime
  does (the register globals, `x86_call`): what of that is the Xbox's is not split off into `xbox/` yet.
  The driver that says which functions are lifted, the order of the analysis, the names and the files
  written stays in each game.
- `xbox/`: the Microsoft Xbox. A game's code is recompiled and decompiled from its XBE on
  [xboxrecomp](https://github.com/sp00nznet/xboxrecomp)'s runtime, not on arcade-decomp's cores; what is
  here is what every Xbox game shares: naming the libraries linked into it, reading it with Ghidra, and
  replacing those libraries at the API the game calls. The tools run from the game's repository and read
  its `analysis/` (the XBE and xboxrecomp's disassembly) and `symbols/symbols.txt`.
  - `tools/`: `xdk_symbols.py`, XbSymbolDatabase's scan of the XBE as `symbols/xdk_symbols.json`;
    `match_libs.py`, the XDK's library code named by matching it against the XDK's own `.lib` files (by
    bytes, by relocations, by calls in order, by likeness); `lib_boundary.py`, each library's frontier (the
    functions something outside it reaches, by a call, a jump or a pointer in the XBE's `.data`) and which
    of them the port already answers; `libraries_out.py`, the traps that take the place of a library's
    functions once it is out of the build.
  - `ghidra/`: Ghidra headless as a reading aid: `prepare.py` (the XBE as a flat image and the names known),
    `XboxSeed.java`, `XboxDecompileAll.java`, `XboxDecompile.java`, `XboxTypes.java` (the project's
    structures, variables and register arguments given to Ghidra), and `show.py`, `readers.py`,
    `through.py` to read its C.
  - `cmake/libraries_out.cmake`: `xbox_libraries_out`, which takes the libraries named out of a game's
    sources and builds their traps.
  - `docs/`: `method.md` (from an XBE to C: the checks, the disassembly, the decompiler's rounds, naming,
    build time, dead ends), `names.md` (naming the libraries), `ghidra.md`, and `libraries.md` (replacing a
    library at its API, and the port's interface with its backends under it).

  Neither the XDK nor a game is here: the `.lib` files are Microsoft's and are read from a folder of the
  user's own.

The material read for reference (Sega's manuals, BlastEm's source, the GEMS research) lives in `external/`,
which git ignores: it is read, never committed.

## Status

- [x] The console's model in C, with the DMA and FIFO rates of Sega's Genesis Software Manual (p. 34) and the
      36 lines of V-Blank it gives for NTSC V28
- [x] `mdref`: boots and plays a cartridge (Sonic the Hedgehog Spinball) with its picture and sound, and
      measures its load per frame
- [x] The translation scaffold with frame timing: Spinball's 18 scenarios, the translated program against
      `mdref --timing frames`
- [ ] The reference's picture from MAME's 315-5313 (today the runtime's VDP draws it), so that the runtime's
      picture is checked against MAME's
- [ ] The timing checked against Nemesis's measures of the VDP's slots, against BlastEm running the same
      input, and against the console
- [ ] The VDP's shadow and highlight, interlace, the window plane's corner cases, six-button pads, PAL
- [x] Neo Geo Pocket Color: `ngpref` boots the real BIOS (a console never set up turns itself off until its
      power button, then asks for its first setup) and a cartridge (Sonic the Hedgehog Pocket Adventure) to its
      title and its first zone, with the same hashes run after run
- [x] `ngpref --jumps` and `--rom-reads`: MAME's TLCS-900 core fetches its instructions through the same reads
      as its data; its RDOP now marks them
- [x] The Neo Geo Pocket Color's K2GE in C, a line at a time: the same pens as MAME's in every line of
      `ngpref`'s runs
- [x] The Neo Geo Pocket Color's board in C (memory, I/O, clock, pad, flash, NVRAM): `ngpref` runs on it with
      the same hashes, and its flash is MAME's on random command sequences
- [x] The rest of the Neo Geo Pocket Color's model in C (the K2GE's registers, the TMP95C061's timers and
      interrupts, the T6W28 and the DACs) and its BIOS's boot in C, each run beside MAME's in `ngpref`
- [x] The TLCS-900/H decoder: the same text and length as MAME's dasm900 at every offset of Sonic Pocket
      Adventure's cartridge, of the BIOS and of an image of every opcode
- [x] The TLCS-900/H translated an instruction at a time (`tlcs900/translate.py`): every instruction Sonic Pocket
      Adventure's scenarios run, the same as MAME's core in `ngpref_translated --check-translated`
- [x] The translated program alone as the CPU from the hand-over on (`ngpref_translated --run-translated`), on
      the runtime's TMP95C061 devices: Sonic Pocket Adventure's scenarios, every hash the reference's in every frame
- [x] Frame timing for the NGP (`ngp/frames.h`; `ngpref --timing frames`) and the program as C functions
      (`tlcs900/analysis.py`, `tlcs900/functions.py`, `ngp/program.h`; `ngpref --run-functions`): Sonic Pocket
      Adventure's scenarios, every hash the reference's in every frame
- [x] The TLCS-900/H lifted to arcade-decomp's IR (`tlcs900/lift.py`, `emit_c.py`, `function.py`), checked against
      MAME's operations on random states (`tlcs900/lift_check.py`)
- [ ] The decompiled TLCS-900/H program, on the runtime's board by frames
- [x] The x86 frontend (`x86/`), from robotech-decomp: on Robotech: Battlecry it writes the same C as it did
      in the game's repository (4,380 functions)
- [ ] The x86 frontend's reader of the program (the XBE) and its calls of the recompiled code apart from the
      processor's part, in `xbox/`; the rest of a game's `decompile.py` (the analysis' rounds, the writing
      of the files) shared

## Using it from a game

The game's `CMakeLists.txt` includes `megadrive/runtime/runtime.cmake`, makes a library that reads its
cartridge (`game_rom_set_load` in `game/extract.h`, `game_program` in `game/data.h`, through
`md_cartridge_load`), sets `MD_GAME_DATA` to it and `MD_ARCADE_CORE` to its arcade-decomp, and includes
`megadrive/reference/reference.cmake`. It also gives the console its frame waits (`md_game_frame_waits` in a
source of its own, in `MD_GAME_DATA` too), and with a translated program in its build folder it calls
`md_translated_program(NAME GENERATED LIBRARIES...)`, which builds `NAME_headless`. The build needs Python 3 (MAME's 68000 and Z80 cores are written at
build time by MAME's own scripts) and a C++20 compiler.

A Neo Geo Pocket Color game does the same with `ngp/`: its `CMakeLists.txt` includes
`ngp/runtime/runtime.cmake`, makes a library that reads its cartridge and the BIOS (`game_rom_set_load` and
`game_bios_load` in `game/extract.h`, `game_program` and `game_bios` in `game/data.h`, through
`md_cartridge_load`, linked with `ngp_cartridge`), sets `NGP_GAME_DATA` to it and `NGP_ARCADE_CORE` to its
arcade-decomp, and includes `ngp/reference/reference.cmake`, which builds `ngpref`.

An Xbox game puts arcade-decomp's root (`tools/core`) and this repository's (`tools/console`) on Python's
path, in that order of need (`x86` imports `decompiler` and `v60.ir` from arcade-decomp), and imports the
frontend as `x86`: `from x86 import arguments, disassembler, driver, emit, function, lift, recompiled`.
`x86/disassembler.py` reads the game's `analysis/` from where it is itself, `tools/console/x86` of the
game's repository; `x86/recompiled.py` reads xboxrecomp's `src/kernel/kernel_bridge.c` from a clone beside
the game's repository. It needs Capstone (`pip install capstone`).

## Legal

- BSD 3-Clause License; see `LICENSE`.
- `megadrive/reference/mame/` holds copies of MAME's files (BSD-3-Clause, their copyright holders; see
  `megadrive/reference/mame/LICENSE`); they go into the reference tools only, never into a game.
  `megadrive/runtime/` follows the behavior of those files; the cores and ymfm are arcade-decomp's (BSD-3-Clause).
- Figures taken from Sega's documentation and from BlastEm are cited where they are used; none of that
  material is in this repository.
- No game's ROM, data or code is in this repository. Sega, Mega Drive and Genesis are trademarks of SEGA; this
  project is not affiliated with or endorsed by SEGA.
