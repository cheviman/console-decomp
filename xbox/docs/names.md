# Naming the libraries in an XBE

An Xbox game's executable is a retail build: no symbols, no map file. A fifth of it or more is not the
game's code but the XDK's libraries and the C runtime, linked statically, and those can be named almost
whole before a line of the game is read. That tells the game's code from the libraries', gives the calls
the game makes into them their real names and arguments, and is what `lib_boundary.py` works from
(`libraries.md`). The figures are the first game's (an XDK 4721 title of 6,590 functions).

## What the XBE says by itself

- The header's library versions: which XDK each library is (D3D8, DSOUND, XAPILIB, LIBCMT...), and with it
  which libraries are there at all. A library with no entry may still be linked (D3DX8 and XGraphics
  leave none): matching against its `.lib` settles it. For the first game, none of `d3dx8.lib`'s 2,622
  functions or `xgraphics.lib`'s 3,096 matched by bytes, and none was 85 % alike by instructions: the
  engine did its own maths and texture work.
- The sections: the XDK's libraries come in sections of their own (`D3D`, `DSOUND`, `XPP` for the USB
  side of XAPI, a codec's), but XAPI's other half and the C runtime lie in `.text` among the game's code.
- Whether the game is C or C++: a C++ runtime (LIBCPMT), `operator new` and `delete`, C++ exception
  handling, `type_info`, `_purecall`. With none of them the game is C, whatever its objects look like
  (handles with tables of functions); only Microsoft's D3D8 and DirectSound are C++ then.

## Three sources, in this order

1. **XbSymbolDatabase** (github.com/Cxbx-Reloaded/XbSymbolDatabase, MIT) recognises the XDK's functions
   and variables by signature, with their calling convention and parameters:

   ```
   XbSymbolDatabaseCLI analysis/default.xbe -e > analysis/xbsymbols.txt
   py -3 tools/console/xbox/tools/xdk_symbols.py analysis/xbsymbols.txt
   ```

   `xdk_symbols.py` writes `symbols/xdk_symbols.json` and reports, a section a line, how many of the
   functions it names are entries of the disassembly; one that is not is a function start the
   disassembler missed. It found 298 symbols in the first game: few, but each with its signature, which
   is what a bridge needs to read an entry's arguments.

2. **The XDK's own `.lib` files**, byte for byte (`tools/match_libs.py --libs FOLDER`). Each function of
   each library is a pattern: its bytes, with what its relocations cover as wildcards. A pattern found at
   exactly one place names it, and each match's relocations then name what they point at: the variables
   the function reads and the functions it calls. 607 functions by bytes and 332 functions and variables
   by relocations; all 123 addresses XbSymbolDatabase also named agreed.

   The `.lib` files seldom are of the game's own XDK, and what changed between the versions does not
   match by bytes. Two more steps name most of that:

   - **calls in order**: a named function whose `.lib` version calls X, Y, Z, and whose code in the XBE
     makes as many calls, calls X, Y, Z there too; round after round, as each function named lends its own
     calls. A function whose calls land on a name that says otherwise lends none (its older version calls
     in another order);
   - **likeness**: an unnamed function among a library's code whose instructions, every number hidden,
     read at least 85 % as one `.lib` function not yet placed, 8 points ahead of the next. Measured first
     on functions already named by bytes, as if they were not (`--check`): 137 of 151 named, all right.

   What to watch: a thin wrapper (one call, its target a wildcard) fits several functions, so a match is
   kept only when its address and where its calls land do not contradict another name; a pattern found at
   several places names none; and a few names are not entries of the disassembly (the C runtime's
   assembly), which the tool that applies the names skips. One entry of 1,085 comes out differently from
   run to run (a kernel import named by its relocation or by a call); not looked into.

3. **By hand**, what is left: a library's helpers nobody exports.

Names carry their library, because the recompiled C defines functions by them and the host links its own C
runtime and Win32: `crt_`, `xapi_`, `krnl_` (the kernel's import stubs), and `d3d_` or `dsound_` for the
names of those libraries that do not already say so.

The result, for the first game: D3D 234 of 251 functions named, DirectSound 298 of 360, the USB side of
XAPI 211 of 233, and the C runtime and XAPI in `.text`.

## What does not name the game's own code

- xboxrecomp's naming paths need RTTI, assert strings, a map file or a known engine's package; a retail
  build of a studio's own engine has none.
- The same game on other consoles: the builds looked at were stripped, with no map file on their discs.
- The studio's next game on the same console: its executable shared 224 strings with the first game's,
  nearly all the C runtime's and XAPI's. Matched function by function (each function's instructions with
  addresses and call targets masked, then the mnemonics alone, then the callees of the pairs), 223 pairs
  out of 5,500 and 10,881 functions, 221 of them the runtime's; by each function's set of distinctive
  constants, for the same source built by another compiler, 32, all the runtime's. A sequel is not the
  same engine until that is measured.

The game's own names come from what the game says and does: its strings, the types it registers at start,
its data files, and its decompiled C read function by function.
