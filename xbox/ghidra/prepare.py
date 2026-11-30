# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        prepare.py
Description: what Ghidra needs to read an Xbox game: its image and the names known so far
Version:     0.1.0
Created:     29-11-2026
Modified:    29-11-2026
Author:      Sebastian Toyos

Ghidra is for reading what the game's own decompiler does not lift yet: its C never goes into the build
(docs/ghidra.md). No XBE loader is needed: this writes the XBE's sections as one flat image at their
addresses (analysis/ghidra/flat.bin, from the lowest section's address) and the list XboxSeed.java marks
before the analysis (analysis/ghidra/seed.txt: "func ADDRESS [NAME]" for each function of
analysis/disasm/functions.json and each `ADDRESS func NAME` line of symbols/symbols.txt, "data ADDRESS
NAME" for each `ADDRESS data NAME` and `ADDRESS var NAME TYPE` line). Where two lines name an address,
the first one in the file is the name. Run from the game's repository:

    py -3 tools/console/xbox/ghidra/prepare.py

It prints the two commands that follow, with the image's base address: the import and the analysis, once,
and the C of every function. XboxTypes.java takes a third file, analysis/ghidra/types.txt, which the game
writes from what it knows (its structures, its variables' types, the registers its functions take); the
script's header has its format.
"""
import json
import os
import re
import struct

REPO = os.getcwd()       # the game's repository: run from its root
HERE = os.path.join(REPO, "analysis", "ghidra")     # where the image, the list and Ghidra's project go
SCRIPTS = os.path.dirname(os.path.abspath(__file__))


def sections(image):
    """The XBE's sections: (address, size in memory, where in the file, size in the file)."""
    base, = struct.unpack_from("<I", image, 0x104)
    count, headers = struct.unpack_from("<II", image, 0x11C)
    found = []
    for index in range(count):
        _, address, size, raw, raw_size, _ = struct.unpack_from("<6I", image, headers - base + index * 56)
        found.append((address, size, raw, raw_size))
    return found


def main():
    os.makedirs(HERE, exist_ok=True)
    with open(os.path.join(REPO, "analysis", "default.xbe"), "rb") as handle:
        xbe = handle.read()
    parts = sections(xbe)
    base = min(address for address, _, _, _ in parts)
    end = max(address + size for address, size, _, _ in parts)
    image = bytearray(end - base)
    for address, size, raw, raw_size in parts:
        stored = min(size, raw_size)
        image[address - base:address - base + stored] = xbe[raw:raw + stored]
    with open(os.path.join(HERE, "flat.bin"), "wb") as out:
        out.write(image)

    names = {"func": {}, "data": {}}
    with open(os.path.join(REPO, "symbols", "symbols.txt"), encoding="utf-8") as handle:
        for line in handle:
            found = re.match(r"([0-9A-Fa-f]{8})\s+(func|data|var)\s+(\w+)", line)
            if found:
                kind = "func" if found.group(2) == "func" else "data"
                names[kind].setdefault(int(found.group(1), 16), found.group(3))
    lines = []
    starts = set()
    for function in json.load(open(os.path.join(REPO, "analysis", "disasm", "functions.json"))):
        address = int(function["start"], 16)
        starts.add(address)
        name = names["func"].get(address)
        lines.append("func %08X%s" % (address, " " + name if name else ""))
    for address, name in sorted(names["func"].items()):
        if address not in starts and base <= address < end:
            lines.append("func %08X %s" % (address, name))
    for address, name in sorted(names["data"].items()):
        if base <= address < end:
            lines.append("data %08X %s" % (address, name))
    with open(os.path.join(HERE, "seed.txt"), "w", encoding="ascii", newline="\n") as out:
        out.write("\n".join(lines) + "\n")
    print("flat.bin: 0x%X bytes from 0x%X; seed.txt: %d lines" % (len(image), base, len(lines)))

    here, scripts = HERE.replace("\\", "/"), SCRIPTS.replace("\\", "/")
    print("\nThen, once (GHIDRA is where Ghidra is):\n")
    print("  GHIDRA/support/analyzeHeadless %s/project game -import %s/flat.bin -overwrite" % (here, here))
    print("      -loader BinaryLoader -loader-baseAddr 0x%X -processor x86:LE:32:default -cspec windows" % base)
    print("      -scriptPath %s -preScript XboxSeed.java %s/seed.txt" % (scripts, here))
    print("\nand the C of every function, with the project kept from that run:\n")
    print("  GHIDRA/support/analyzeHeadless %s/project game -process flat.bin -noanalysis" % here)
    print("      -scriptPath %s -postScript XboxDecompileAll.java %s/out/all.c" % (scripts, here))


if __name__ == "__main__":
    main()
