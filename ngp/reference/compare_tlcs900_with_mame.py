# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        compare_tlcs900_with_mame.py
Description: decodes every byte offset of TLCS-900/H images with tlcs900/disassembler.py and with MAME's dasm900, and
             diffs them
Version:     0.1.0
Created:     27-11-2026
Modified:    27-11-2026
Author:      Sebastian Toyos

Usage: py tools/console/ngp/reference/compare_tlcs900_with_mame.py --oracle build/bin/oracle_tlcs900.exe
           [--image FILE@BASE]... [--work DIR] [--opcodes-only]
The oracle is oracle_tlcs900 (ngp/reference/oracle_tlcs900.cpp, built by reference.cmake). Each --image is a file
read as the CPU reads it at BASE (hexadecimal; a multiple of the file's size, a power of two): a game's cartridge
at 200000, the console's BIOS at FF0000. Both sides decode every offset of it, reading the bytes that follow and
wrapping at its end, with the TMP95C061's names, the ones ngpref's --log writes. A second image, built here, holds
every opcode of every table after each of the forms that lead to it (no prefix; the register prefixes 80-BF with
and without a displacement; the memory prefixes C0-C5, D0-D5, E0-E5 and F0-F5 in each of their addressing modes;
the register prefixes C8-CF, D8-DF, E8-EF and their extended forms C7, D7, E7), each followed by operand bytes, once
with small positive values and once with values that need a sign; then every register code after each form that
reads one, and every value of the first operand byte of each opcode whose operand MAME names (an 8- or 16-bit
address or immediate, a control register). It is decoded with no names and with the TMP95C061's. Every line is
the address, the length and MAME's text; the run fails on the first 20 differences it prints, or on any.
"""
import argparse
import subprocess
import sys
from pathlib import Path

CONSOLE = Path(__file__).resolve().parents[2]    # console-decomp (the game's tools/console)
sys.path[:0] = [str(CONSOLE)]
from tlcs900 import disassembler, tables  # noqa: E402

# The patterns of operand bytes that follow each prefix form's bytes and the opcode: small positive values, and
# values that need a sign (a displacement of 80 or FF, a 16-bit FF80)
PATTERNS = (bytes((0x05, 0x34, 0x12, 0x00, 0x56, 0x78)), bytes((0x80, 0xFF, 0x7F, 0xFE, 0x81, 0x90)))

# The operand kinds whose first byte MAME may print as a name: TMP95C061_NAMES for an address or immediate of 8 or
# 16 bits, TMP95C061_CONTROL_REGISTERS for LDC's control register
NAMED_KINDS = {"I8", "I16", "M8", "M16", "CR8", "CR16", "CR32"}

# Each memory prefix's mode 3 code bytes: (xrr) and (xrr+d16) with a register code, the "unknown" 02, (xrr+r8),
# (xrr+r16), (pc+d16), and two codes of mode 3 MAME decodes none of
MODE3_CODES = ((0xE0,), (0xE1, 0x34, 0x12), (0xE2,), (0x03, 0xE4, 0xE1), (0x07, 0xF0, 0xE4), (0x13, 0x80, 0xFF),
	(0x0B,), (0xFF,))


def prefix_forms(table_name):
	"""The byte strings that lead to a second byte's table, each with a pattern's bytes standing for its
	displacement or address: a list of functions of the pattern."""
	first = {"MNEMONIC_80": 0x80, "MNEMONIC_88": 0x88, "MNEMONIC_90": 0x90, "MNEMONIC_98": 0x98,
		"MNEMONIC_A0": 0xA0, "MNEMONIC_B0": 0xB0, "MNEMONIC_B8": 0xB8, "MNEMONIC_C0": 0xC0,
		"MNEMONIC_C8": 0xC8, "MNEMONIC_D0": 0xD0, "MNEMONIC_D8": 0xD8, "MNEMONIC_E0": 0xE0,
		"MNEMONIC_E8": 0xE8, "MNEMONIC_F0": 0xF0}[table_name]
	forms = []
	if first in (0x80, 0x90, 0xA0, 0xB0):
		for register in range(8):
			forms.append(lambda pattern, b=first + register: bytes((b,)))
		if first == 0xA0:    # A8-AF lead to A0's table too
			for register in range(8):
				forms.append(lambda pattern, b=0xA8 + register: bytes((b, pattern[0])))
	elif first in (0x88, 0x98, 0xB8):
		for register in range(8):
			forms.append(lambda pattern, b=first + register: bytes((b, pattern[0])))
	elif first in (0xC0, 0xD0, 0xE0, 0xF0):
		forms.append(lambda pattern, b=first: bytes((b, pattern[0])))
		forms.append(lambda pattern, b=first + 1: bytes((b, pattern[0], pattern[1])))
		forms.append(lambda pattern, b=first + 2: bytes((b, pattern[0], pattern[1], pattern[2])))
		for code in MODE3_CODES:
			forms.append(lambda pattern, b=first + 3, c=code: bytes((b,)) + bytes(c))
		forms.append(lambda pattern, b=first + 4: bytes((b, 0xE8)))
		forms.append(lambda pattern, b=first + 5: bytes((b, 0xF1)))
	else:    # C8, D8, E8: the current bank's registers and the extended register byte after C7, D7, E7
		for register in range(8):
			forms.append(lambda pattern, b=first + register: bytes((b,)))
		forms.append(lambda pattern, b=first - 1: bytes((b, 0xE4)))
	return forms


def code_forms():
	"""The forms that read a register code byte, as functions of the code: C7/D7/E7 r, the memory prefixes'
	(xrr), (xrr+d16), (-xrr), (xrr+), and both codes of (xrr+r8) and (xrr+r16). With the table each leads to."""
	forms = []
	for first, table in ((0xC7, "MNEMONIC_C8"), (0xD7, "MNEMONIC_D8"), (0xE7, "MNEMONIC_E8")):
		forms.append((table, lambda code, b=first: bytes((b, code))))
	for first, table in ((0xC0, "MNEMONIC_C0"), (0xD0, "MNEMONIC_D0"), (0xE0, "MNEMONIC_E0"), (0xF0, "MNEMONIC_F0")):
		forms.append((table, lambda code, b=first + 3: bytes((b, code & 0xFC))))
		forms.append((table, lambda code, b=first + 3: bytes((b, (code & 0xFC) | 1, 0x34, 0x12))))
		forms.append((table, lambda code, b=first + 4: bytes((b, code))))
		forms.append((table, lambda code, b=first + 5: bytes((b, code))))
		forms.append((table, lambda code, b=first + 3: bytes((b, 0x03, code, 0xE4))))
		forms.append((table, lambda code, b=first + 3: bytes((b, 0x03, 0xE0, code))))
		forms.append((table, lambda code, b=first + 3: bytes((b, 0x07, code, 0xE4))))
		forms.append((table, lambda code, b=first + 3: bytes((b, 0x07, 0xE0, code))))
	return forms


def opcode_image():
	"""The image of every opcode (the module's docstring); padded with NOPs to a power of two, as the oracle
	wants."""
	sequences = []
	for pattern in PATTERNS:
		for op in range(256):
			if tables.MNEMONIC[op][0] in ("80", "88", "90", "98", "A0", "A8", "B0", "B8", "C0", "oC8", "D0",
					"oD8", "E0", "E8", "F0"):
				continue
			sequences.append(bytes((op,)) + pattern)
		for table_name in ("MNEMONIC_80", "MNEMONIC_88", "MNEMONIC_90", "MNEMONIC_98", "MNEMONIC_A0",
				"MNEMONIC_B0", "MNEMONIC_B8", "MNEMONIC_C0", "MNEMONIC_C8", "MNEMONIC_D0", "MNEMONIC_D8",
				"MNEMONIC_E0", "MNEMONIC_E8", "MNEMONIC_F0"):
			for form in prefix_forms(table_name):
				for op in range(256):
					sequences.append(form(pattern) + bytes((op,)) + pattern[1:])
	# Every register code after each form that reads one, with two opcodes for each code, so that every opcode
	# comes after every form too
	for table_name, form in code_forms():
		for code in range(256):
			for op in (code, (code * 5 + 3) & 0xFF):
				sequences.append(form(code) + bytes((op,)) + PATTERNS[0])
	# Every value of the first operand byte of each opcode whose operand MAME may name, after the table's first
	# form (the second byte of a 16-bit value 00, then 01)
	for table_name in [name for name in dir(tables) if name.startswith("MNEMONIC") and name != "MNEMONIC_TEXT"]:
		table = getattr(tables, table_name)
		form = (lambda pattern: b"") if table_name == "MNEMONIC" else prefix_forms(table_name)[0]
		for op, (mnemonic, operand1, operand2) in enumerate(table):
			if operand1 in NAMED_KINDS or operand2 in NAMED_KINDS:
				for value in range(256):
					for high in (0x00, 0x01):
						sequences.append(form(PATTERNS[0]) + bytes((op, value, high, value, high, 0x00)))
	image = b"".join(sequences)
	size = 1 << (len(image) - 1).bit_length()
	return image + bytes(size - len(image))


def our_line(mem, address, names):
	instruction = disassembler.decode(mem, address, names)
	return f"{address:06X} {instruction.length} {instruction.text}"


def compare(oracle, name, image, base, names, work):
	"""Decode every offset of the image at 'base' on both sides; returns the number of differences."""
	image_path = work / f"tlcs900_{name}.bin"
	image_path.write_bytes(image)
	mame_path = work / f"mame_tlcs900_{name}_{names}.txt"
	subprocess.run([str(oracle), str(image_path), hex(base), "0", hex(len(image)), str(mame_path), names],
		check=True)
	mem = disassembler.FlatMemory(image, len(image) - 1)
	our_names = disassembler.TMP95C061 if names == "tmp95c061" else disassembler.NO_NAMES

	differences = 0
	compared = 0
	with open(mame_path, encoding="ascii") as mame_file:
		for offset, mame_line in zip(range(len(image)), mame_file):
			mame_line = mame_line.rstrip("\n")
			ours = our_line(mem, base + offset, our_names)
			compared += 1
			if ours != mame_line:
				differences += 1
				if differences <= 20:
					print(f"MAME: {mame_line}\nOURS: {ours}\n")
	if compared != len(image):
		print(f"{name}: MAME printed {compared} lines for {len(image)} offsets")
		differences += len(image) - compared
	print(f"{name} ({names}): {compared} offsets compared, {differences} differences")
	return differences


def main():
	parser = argparse.ArgumentParser(description=__doc__.split("\n")[3].strip())
	parser.add_argument("--oracle", required=True, type=Path, help="oracle_tlcs900's executable")
	parser.add_argument("--image", action="append", default=[], help="FILE@BASE (BASE hexadecimal)")
	parser.add_argument("--work", type=Path, default=Path("build") / "reference", help="where the images and "
		"MAME's lines go")
	parser.add_argument("--opcodes-only", action="store_true", help="only the image of every opcode")
	arguments = parser.parse_args()
	if not arguments.oracle.exists():
		raise SystemExit(f"{arguments.oracle} not found")
	arguments.work.mkdir(parents=True, exist_ok=True)

	opcodes = opcode_image()
	differences = compare(arguments.oracle, "opcodes", opcodes, 0, "none", arguments.work)
	differences += compare(arguments.oracle, "opcodes", opcodes, 0, "tmp95c061", arguments.work)
	if not arguments.opcodes_only:
		for spec in arguments.image:
			path, _, base = spec.rpartition("@")
			image = Path(path).read_bytes()
			differences += compare(arguments.oracle, Path(path).stem, image, int(base, 16), "tmp95c061",
				arguments.work)
	return 0 if differences == 0 else 1


if __name__ == "__main__":
	sys.exit(main())
