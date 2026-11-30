"""
Name:        lib_boundary.py
Description: the frontier of each library statically linked into an Xbox game: which of its functions
             something outside it reaches (the API to answer on the host), who reaches each, and which
             the port already answers
Version:     0.1.0
Created:     29-11-2026
Modified:    29-11-2026
Author:      Sebastian Toyos

An Xbox game carries its libraries inside its executable: the XDK's Direct3D 8, DirectSound and XAPI, the
C runtime, a video codec. They drive the console's hardware, so a port replaces them at the API the game
calls instead of decompiling them (docs/libraries.md). A library is out of the port when none of its
functions runs: every entry something outside it reaches is answered by host code. This lists those
entries: a call or a jump from outside the library (the disassembly's cross-references), or the function's
address in the XBE's .data (the C runtime's start-up table of static constructors: the disassembly has no
reference for a word of data that is not in an instruction). And it marks the ones the port already takes:
"by hand" when a hand-written source defines NAME and never calls the library's (the entry is answered),
"wrapped" when it still calls the recompiled body, NAME_gen (the port sees the call, and the library's code
runs after it). "left" counts the entries neither.

What it reads, in the game's repository (--game, the current folder by default):
  analysis/disasm/functions.json, xrefs.json   the disassembly: each function's start, end and name, and
                                               each reference's from, to and type (--disasm)
  symbols/symbols.txt                          its `ADDRESS file PATH` lines, which say the file each
                                               stretch of code goes to (--symbols)
  analysis/default.xbe                         the executable (--xbe)
  src/*.c                                      the hand-written sources (--sources, a glob)

Which files are libraries is the game's to say: --each FOLDER makes each file under that folder a library
(xdk: xdk/d3d8, xdk/dsound...), --whole FOLDER makes the folder one library (a codec split over many
files). Everything else is the game's own code.

  py -3 lib_boundary.py --each xdk --whole bink              the summary, a library a line
  py -3 lib_boundary.py --each xdk --whole bink d3d8         that library's entries: address, name, who
  py -3 lib_boundary.py --each xdk --whole bink --json OUT   all of it, for other tools
"""
import argparse
import bisect
import glob
import json
import os
import re
import struct
import sys


def load_files(path):
    """The symbols' file lines: the sorted starts and the file each stretch goes to."""
    starts, paths = [], []
    with open(path, encoding="utf-8") as handle:
        for line in handle:
            found = re.match(r"([0-9A-Fa-f]{8})\s+file\s+(\S+)", line)
            if found:
                starts.append(int(found.group(1), 16))
                paths.append(found.group(2))
    order = sorted(range(len(starts)), key=lambda i: starts[i])
    return [starts[i] for i in order], [paths[i] for i in order]


def library_of(path, each, whole):
    """The library a generated file belongs to, or 'game' for the game's own."""
    folder = path.split("/")[0]
    if folder in whole:
        return folder
    if folder in each and "/" in path:
        return path
    return "game"


def data_pointers(xbe, function_starts):
    """The words of the XBE's .data that are the address of a function: (where, the function)."""
    with open(xbe, "rb") as handle:
        image = handle.read()
    base, = struct.unpack_from("<I", image, 0x104)
    count, headers = struct.unpack_from("<II", image, 0x11C)
    starts = set(function_starts)
    found = []
    for index in range(count):
        _, address, _, raw, raw_size, name = struct.unpack_from("<6I", image, headers - base + index * 56)
        if image[name - base:image.index(b"\0", name - base)] != b".data":
            continue
        for offset in range(0, raw_size - 3, 4):
            value, = struct.unpack_from("<I", image, raw + offset)
            if value in starts:
                found.append((address + offset, value))
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("names", nargs="*", help="libraries to list entry by entry (their file's name)")
    parser.add_argument("--game", default=".", help="the game's repository")
    parser.add_argument("--each", action="append", default=[], help="a folder whose files are a library each")
    parser.add_argument("--whole", action="append", default=[], help="a folder that is one library")
    parser.add_argument("--disasm", default="analysis/disasm")
    parser.add_argument("--symbols", default="symbols/symbols.txt")
    parser.add_argument("--xbe", default="analysis/default.xbe")
    parser.add_argument("--sources", default="src/*.c")
    parser.add_argument("--json", help="write everything to this file")
    args = parser.parse_args()
    if not args.each and not args.whole:
        parser.error("say which folders are libraries: --each FOLDER, --whole FOLDER")

    def at(path):
        return os.path.join(args.game, path)

    functions = json.load(open(at(os.path.join(args.disasm, "functions.json"))))
    xrefs = json.load(open(at(os.path.join(args.disasm, "xrefs.json"))))
    file_starts, file_paths = load_files(at(args.symbols))
    function_starts = [int(f["start"], 16) for f in functions]
    by_start = {int(f["start"], 16): f for f in functions}
    sources = ""
    for path in glob.glob(at(args.sources)):
        with open(path, encoding="utf-8", errors="replace") as handle:
            sources += handle.read()

    def library_at(address):
        index = bisect.bisect_right(file_starts, address) - 1
        return library_of(file_paths[index], args.each, args.whole) if index >= 0 else "game"

    def function_at(address):
        index = bisect.bisect_right(function_starts, address) - 1
        if index < 0:
            return None
        function = functions[index]
        return function if address <= int(function["end"], 16) else None

    libraries = []
    for path in file_paths:
        library = library_of(path, args.each, args.whole)
        if library != "game" and library not in libraries:
            libraries.append(library)
    libraries.sort()

    entries = {library: {} for library in libraries}
    for xref in xrefs:
        target = int(xref["to"], 16)
        if target not in by_start:
            continue
        library = library_at(target)
        if library == "game":
            continue
        origin = int(xref["from"], 16)
        origin_library = library_at(origin) if function_at(origin) else "data"
        if origin_library == library:
            continue
        entry = entries[library].setdefault(target, {"from": {}, "kinds": set()})
        entry["from"][origin_library] = entry["from"].get(origin_library, 0) + 1
        entry["kinds"].add(xref["type"])
    for where, target in data_pointers(at(args.xbe), function_starts):
        library = library_at(target)
        if library == "game":
            continue
        entry = entries[library].setdefault(target, {"from": {}, "kinds": set()})
        entry["from"][".data"] = entry["from"].get(".data", 0) + 1
        entry["kinds"].add("pointer at 0x%08X" % where)

    result = {}
    for library in libraries:
        total = sum(1 for start in function_starts if library_at(start) == library)
        rows = []
        for address in sorted(entries[library]):
            name = by_start[address].get("name") or "sub_%08X" % address
            wrapped = bool(re.search(r"\b(%s|sub_%08X)_gen\b" % (re.escape(name), address), sources))
            by_hand = bool(re.search(r"^void %s\(void\)\s*$" % re.escape(name), sources, re.M))
            rows.append({"address": "0x%08X" % address, "name": name,
                         "from": entries[library][address]["from"],
                         "kinds": sorted(entries[library][address]["kinds"]),
                         "wrapped": wrapped, "by_hand": by_hand and not wrapped})
        result[library] = {"functions": total, "entries": rows}

    if args.json:
        with open(args.json, "w", encoding="utf-8") as handle:
            json.dump(result, handle, indent=1)
        return 0
    if args.names:
        for library in libraries:
            if library.split("/")[-1] not in args.names:
                continue
            for row in result[library]["entries"]:
                who = ", ".join("%s %d" % item for item in sorted(row["from"].items()))
                print("%s  %-52s %s  [%s]%s" % (row["address"], row["name"], who, " ".join(row["kinds"]),
                                                "  wrapped" if row["wrapped"] else
                                                "  by hand" if row["by_hand"] else ""))
        return 0
    print("%-14s %9s %8s %8s %8s %6s" % ("library", "functions", "entries", "by hand", "wrapped", "left"))
    for library in libraries:
        rows = result[library]["entries"]
        by_hand = sum(1 for row in rows if row["by_hand"])
        wrapped = sum(1 for row in rows if row["wrapped"])
        print("%-14s %9d %8d %8d %8d %6d" % (library, result[library]["functions"], len(rows), by_hand,
                                             wrapped, len(rows) - by_hand - wrapped))
    return 0


if __name__ == "__main__":
    sys.exit(main())
