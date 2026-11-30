# The libraries of an Xbox game: replaced at their API, not decompiled

An Xbox game carries its libraries inside its executable. The XDK's Direct3D 8, DirectSound and XAPI, the C
runtime and whatever codec the game licensed are linked statically into the XBE, a fifth of its code or more.
They are not the game: they drive the console's hardware (the NV2A's pushbuffer, the MCPX's audio processor,
the USB host controller) or belong to someone else. So the decompilation leaves them alone and the port
replaces each one at the API the game calls. This is how a library is taken out, and how to know it is out.

## The frontier

A library is out when none of its functions runs. What has to be answered is its frontier: the functions
something outside it reaches.

- A call or a jump from the game's code, or from another library (the codec calls XAPI's threads and files,
  the C runtime sits on XAPI's heap, Direct3D takes its memory from XAPI).
- A pointer in the XBE's `.data`. The C runtime's start-up runs a table of static constructors, and a
  library's are in it. No instruction refers to them, so a disassembly's cross-references do not show them.

`tools/lib_boundary.py` lists the frontier of each library from the game's disassembly, its symbols' file
lines and the XBE, and says of each entry whether the port answers it:

- **by hand**: a hand-written source defines the entry and never calls the library's code;
- **wrapped**: the port sees the call first and the library's recompiled body (`NAME_gen`) runs after it. The
  library still runs: a wrapper is a step, not an answer;
- **left**: neither.

The frontier is small beside the library. In the first game this was used on, DirectSound was 360 functions
behind 34 entries, and the USB side of XAPI 233 behind 11.

## Out of the build, with traps

Once no entry of a library is left or wrapped, its recompiled C leaves the build. The dispatch table and the
callers still name its functions, so `tools/libraries_out.py` writes a file with a trap in place of each: a
function that reports its name and exits. `cmake/libraries_out.cmake` does both from the game's build:

```cmake
include(tools/console/xbox/cmake/libraries_out.cmake)
file(GLOB HAND_SOURCES CONFIGURE_DEPENDS "src/*.c")
xbox_libraries_out(RECOMP_GEN_SOURCES
    GENERATED "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/gen/xdk"
    LIBRARIES dsound xapi_usb
    HAND ${HAND_SOURCES})
```

The game's scenarios passing with the library out is the proof that nothing of it runs. A trap reached is
not a failure of the method: it names the entry the frontier missed, and that one gets answered. Keep in
mind what the scenarios compare: frames and saved files say nothing about sound.

A switch that chooses at run time between the port's answer and the library's own (to run the library on
an emulated chip, say) goes when the library goes: with the switch there, the library is still in the build
and still has to be kept working.

## Before writing an entry

- **Its contract is read from the library's code**, not guessed from the PC's API of the same name: how many
  arguments it pops, what it returns on each path, what it writes through its pointers, what it leaves in
  the last error. A local model maps this well from the recompiled C, an entry at a time; what it says is
  checked against the code before it is used.
- **Who calls it decides when it can go.** An entry only another library reaches goes when that library
  goes. XAPI cannot leave before the codec (the only one that makes threads), the C runtime (its `malloc` is
  on XAPI's heap) and Direct3D do; what can be done first is what the game itself calls.
- **Entries that share a handle move together.** A file handle goes from `CreateFileA` to `ReadFile`,
  `SetFilePointer`, `GetFileSize` and `CloseHandle`: answer one by hand and the others, still the library's,
  get a handle they do not know. The runtime under the library (the kernel's replacement) keeps its own
  table of the game's handles, private to it, so hand-written code cannot pass a game's handle down to it
  either. The port's files get a handle table of their own, in a range no kernel handle falls in, and the
  entry that closes any handle tells them apart by that range while other libraries still use the kernel's.
- **The start is the library's too.** The XBE's entry point is XAPI's: it makes the heap, sets the drive
  letters, runs the C runtime's start-up and only then calls the game's `main`. The port's own start has to
  do that before XAPI can leave.
- **Timing is behaviour.** A game that reads its files overlapped ends a load on the frame the read
  completes; a pad found at the first call instead of after the USB stack's enumeration is found frames
  earlier. The scenarios, compared frame by frame, say whether the answer is the same game.

## An interface of the port's own, and backends under it

What answers an entry does not call the host's system directly. It calls an interface of the port (video,
sound, input, files and saves, threads, time), as Doom's game code calls `i_video`, `i_sound` and `i_system`,
and a backend per platform implements it: Direct3D 11 or Vulkan or Metal, XAudio2 or SDL. The bridge keeps
what is the game's and the console's (the XDK's values translated, the game's state arrays read, the vertex
programs), which is the same on every platform; the backend is the only part written again for another one.
A bridge written straight against one platform's API has to be opened again for the second.
