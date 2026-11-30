# From an XBE to C: what the first game taught

An Xbox game is decompiled in two stages. First the XBE is recompiled, instruction by instruction, into C
that runs on a runtime in place of the console ([xboxrecomp](https://github.com/sp00nznet/xboxrecomp)): the
game plays, and nothing in it reads as written. That is the scaffold. Then the game's functions are
decompiled one set at a time into readable C (arcade-decomp's decompiler with an x86 frontend), each taking
its recompiled version's place while the game keeps running, until the scaffold is gone. This is what that
took on the first game (a 2002 title built with XDK 4721 and MSVC, 6,590 functions, 5,150 of them the
game's), in the order it matters for the next one. `names.md`, `ghidra.md` and `libraries.md` go deeper.

## The checks come first

- **Scenarios compared frame by frame.** A scenario is a pad script by frame, how many frames to run and how
  often to dump one. Every clock the game reads is tied to the frames presented (the performance counter,
  the tick count, the date `time()` seeds `srand` with and saves are stamped with, the kernel's system
  time), and the game runs on an empty save folder of its own, so two runs of one build give the same
  frames and the same saved files. Every change has to leave them as they were.
- **The original as the reference.** The same scenarios run on the original XBE in an emulator (xemu),
  patched to answer the same functions the port replaces (the swap counted, the clocks, the pad) and to
  count its frames from the game's first present. Counting the emulator's flips is not enough: the
  console's clock goes on while the game loads, and the start-up flips before the game presents anything.
  A scenario fails when a frame is further from the original's than its limit (the mean difference of the
  channels; 1.5 where the console's 1280 columns halved to 640 are all that differs). It found what a
  comparison between two builds of the port cannot: a texture matrix the bridge left still, the fog's
  depth taken with the wrong sign, a render target drawn to the back buffer.
- **A cheat code that opens every mission** puts all of the game in reach of a scenario; look for the
  game's own before writing saves by hand.
- **A function against its machine code.** The toolkit's conformance harness runs a function written by
  hand and the original with the same arguments. It needs the XBE's uninitialised data mapped (zero, as the
  loader leaves it), the game's own memory compared and not only what the arguments point at, and `edx`
  left out after a function that hands back 32 bits or nothing. It serves leaf functions; most of a game's
  functions take pointers and fault on made-up arguments, and for those the scenarios are the check.
- **Halving.** When a set of newly decompiled functions breaks a scenario, build half of them. But a
  function's signature depends on whether its callers are decompiled, so a build of part of the set does
  not test the rest: turning a round's changes off one at a time finds what halving cannot.
- **What is not deterministic is the runtime's threads**, not the game: a GPU interrupt's deferred call on
  a timer thread, the sound mixer's thread against the game's reads of the play cursor. One run in ten
  went its own way at a fixed frame until the mixer followed the frames' own clock. Under another heavy
  process two scenarios diverged that pass alone: run them alone.

## The disassembly

- Functions the disassembler missed are found when the game calls them through a pointer: the build
  records every target of an indirect call and a pipeline step feeds them back as function starts. Run the
  game through its scenarios, feed back, disassemble again, until no indirect call is left unresolved.
- A function the disassembler splits works only if every jump between its pieces lands on a function
  start. A jump into the middle of a piece becomes a call to a stub that returns without running anything:
  log the stubs reached and seed each one. One such piece was a mission's epilogue: a fade that never
  cleared and a stack that lost bytes every tick.
- MSVC's sparse switches index a byte table of their own before the jump table; `memmove` jumps through a
  table indexed from -4 to -1; fill between functions is `int3`, `nop` and multi-byte nops such as
  `lea ecx, [ecx+0]`, and `lea esp, [esp]` before a loop is fill too, not an address being taken.
- Classify every byte of the XBE (code, data described, data reached, fill, unknown) and count the unknown:
  it is what says the disassembly is complete, and later what data still has no type.

## One place for what is known

`symbols.txt` holds every name, each function's description, the file each stretch of code goes to, and
the game's variables and structures; the tools read it and write the generated C from it. A name says what
the thing is or there is none: an address, an offset or a type's number is not a name, and a report counts
any that reaches the C. The recompiled C is laid out in files by subject from the file lines, the
libraries in folders of their own (`xdk/`, a codec's), which is what tells the game's code from theirs.

## The decompiler, round by round

The count is the game's functions in the build as decompiled C, of 5,150: 1,333, then 2,610, 2,910, 3,328,
3,726, 4,259, 4,374. What each step needed:

- **Decompiled C that calls recompiled code.** A function no longer needs every callee decompiled: a call
  to one that stays recompiled is made as the recompiled code makes it, registers in the globals, arguments
  on the guest's stack under the return address. This doubled the build at once. It needs, for every
  function of the program, what it reads, what it writes and what it drops from the stack, worked out from
  the machine code: `stdcall` or `cdecl` by what the callee and the caller drop, the kernel's by the
  toolkit's table, the C runtime's `_chkstk`, `__SEH_prolog` and `__SEH_epilog` by what they do to their
  caller's frame.
- **A function that ends by jumping to another passes its arguments on**, so it takes as many as that one.
- **The stack in memory** for the functions whose stack cannot become variables (a local's address handed
  on, `ebp` as a frame, a variable argument list): their pushes and locals stay in the guest's stack.
- **The x87.** Its stack is not a stack in the C: its depth at every instruction is known before the code
  runs, and `st(i)` is the variable of its depth. Values are doubles rounded as the control word says, and
  the control word is not always the console's default: the game set 53 bits of precision in its missions.
  The compare idiom (`fcom; fnstsw ax; test ah, mask; jcc`) is a branch on the compare, NaN as the x87 has
  it. A `jmp _ftol2` that ends a function is still a conversion. MSVC's intrinsics (`_CIpow`, `_CIacos`...)
  take their values from the x87's stack and run on through their return address.
- **Floats handed back** in `st(0)`: the function returns a double; the recompiled code that calls it finds
  the float pushed.
- **Calls through a pointer** go in only where what the callee drops is certain: the kernel's, what the
  functions a run saw it reach agree on, or nothing where the caller drops the arguments right after. A
  guessed `stdcall` puts the C's frame where the original may not have it.
- **The roots of the code not known.** A few library functions the analysis could not follow (an x87
  helper, a pool's free ending in a jump through the kernel's table, `memmove`) kept a thousand of the
  game's functions out, each through its callers. Count what is behind each root and take the largest
  first.
- **Counting a call's arguments.** By what the caller drops right after the call, else every word pushed
  for it since the call before, never fewer than the callee reads. Counted by the most a caller drops
  after several calls together (`add esp, 0x118`), a `printf`-like function read 70 words of its callers'
  stacks and three missions went their own way.
- **One function the C writer refuses takes its callers with it**, and theirs: keep the list of the ones
  refused and run the analysis again without them, so they stay recompiled alone.

## The data before the names

Name and type the data before the functions, so that the C never reads the program's bytes by their
address: the constants of `.rdata` as their values (a float written in the fewest digits that make it),
the variables and tables of `.data` by name and structure, then the functions. Parameters named in the
symbols name themselves in every caller: eight lines took 1,869 `arg` names out of the first game's C.

## Naming at volume

Most of a retail game has no name anywhere. What worked: each unnamed function's decompiled C with its
call sites to a language model for a name and a sentence or a refusal, the answer's form checked by a
script (one line a function, a name no other symbol has, no placeholder), and every name then reviewed
against the code by a model of another family (a model reviewing its own drafts agrees with them). In
waves, each on the C the one before named: 1,721, 793, 309, 128 of 3,307. Such names are a reading to
correct, not a finding; the ones refused are the functions whose data has no names yet, which is the
reason to do the data first.

Sources of names that are findings: the game's strings, the types it registers at start with their
callbacks, its data files read as the game reads them, and its texts by number.

## Time

The decompiler's build of the whole game went from 26 minutes to 2 and a quarter: the analysis of the
program kept between builds and reused when nothing it is worked out from changed (a round of names does
not change it), the data flow going through a function again only where its summary can come out
different, and Python 3.14 with its own compiler on (`PYTHON_JIT=1`; not the free-threaded build, which
has none). Measure by stage before changing anything: 80 % was the data flow, solved five times.

## Dead ends

- "The pad does not reach the game" (the logos did not skip): it did; the movies cannot be skipped.
- "The text draws as rectangles because its texture is sampled wrong": the simple render states (blending,
  the alpha test), which a pure-device build never stores in D3D's array.
- "The scene waits for a sound to finish": no buffer stayed playing; a fade quad stayed at 98 %.
- "The fixed pipeline's vertex blending skins the model": `VERTEXBLEND` was 0; each part's matrix went to a
  vertex program's constants.
- "The game ignores the pad until the music's first section ends": the USB model read the game's code for
  its control area, because the contiguous memory arena handed out pages inside the XBE's image once a
  library no longer took its 7.7 MB first. Keep the image's pages out of that arena, as the console does.

Each was settled by measuring (a trace of every buffer's status, the render states at the draw, the
address a structure came back at), not by reading more code.
