# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        test_disassembler.py
Description: the check of the decoder's structured fields (disassembler.py): operands, forms, flow, prefix, width
Version:     0.1.0
Created:     27-11-2026
Modified:    27-11-2026
Author:      Sebastian Toyos

MAME's text and length are checked by ngp/reference/compare_tlcs900_with_mame.py at every offset; what MAME does not
print is checked here, on instructions chosen for it, each with the text MAME's oracle_tlcs900 gives for its bytes:
the jumps, branches, calls and returns with and without a condition (T, F and the others), the targets of JR, JRL,
CALR, DJNZ and of JP and CALL on an absolute and a PC-relative form, the memory forms of the prefixes with their
signed displacements, steps and index registers, the register prefixes and the extended register byte, a control
register by its TMP95C061 name and without names, a name for an 8-bit address, SWI, NOP and an undefined opcode.
  py tools/console/tlcs900/test_disassembler.py
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tlcs900 import disassembler as dis  # noqa: E402

failures = []


def expect(what, got, wanted):
	if got != wanted:
		failures.append(f"{what}: got {got!r}, expected {wanted!r}")


# (address, bytes, MAME's text with the TMP95C061's names, flow, target, condition, prefix, opcode, size,
#  [operand fields...])
CASES = [
	(0x200000, "1e3412", "calr 0x201237", "call", 0x201237, None, None, 0x1E, 0,
		[dict(kind="D16", mode="relative", value=0x201237)]),
	(0x200003, "66fe", "jr Z,0x200003", "branch", 0x200003, "Z", None, 0x66, 0,
		[dict(kind="CC", mode="condition", value=6, text="Z"), dict(kind="D8", mode="relative", value=0x200003)]),
	(0x200005, "6810", "jr T,0x200017", "jump", 0x200017, "T", None, 0x68, 0, None),
	(0x200007, "6010", "jr F,0x200019", "normal", 0x200019, "F", None, 0x60, 0, None),
	(0x200009, "1b563412", "jp 0x123456", "jump", 0x123456, None, None, 0x1B, 0,
		[dict(kind="I24", mode="immediate", value=0x123456, size=24)]),
	(0x20000D, "b1d8", "jp T,XBC", "jump", None, "T", 0xB1, 0xD8, 0,
		[dict(kind="CC", mode="condition", value=8), dict(kind="M", mode="address", form="register", reg="XBC")]),
	(0x20000F, "b0f6", "ret Z", "branch", None, "Z", 0xB0, 0xF6, 0, None),
	(0x200011, "b0f8", "ret T", "return", None, "T", 0xB0, 0xF8, 0, None),
	(0x200013, "b0f0", "ret F", "normal", None, "F", 0xB0, 0xF0, 0, None),
	(0x200015, "f2563412e8", "call T,0x123456", "call", 0x123456, "T", 0xF2, 0xE8, 0,
		[dict(kind="CC", mode="condition", value=8), dict(kind="M", mode="address", form="absolute", value=0x123456)]),
	(0x20001A, "f313feffd8", "jp T,0x20001c", "jump", 0x20001C, "T", 0xF3, 0xD8, 0,
		[dict(kind="CC"), dict(kind="M", mode="address", form="pc_disp", value=0x20001C, disp=-2)]),
	(0x20001F, "c3e1341221", "ld A,(XWA+0x1234)", "normal", None, None, 0xC3, 0x21, 8,
		[dict(kind="C8", mode="register", reg="A", size=8),
		 dict(kind="M", mode="memory", form="register_disp", reg="XWA", disp=0x1234, text="(XWA+0x1234)")]),
	(0x200024, "c3e1008021", "ld A,(XWA+0x8000)", "normal", None, None, 0xC3, 0x21, 8,
		[dict(kind="C8"), dict(kind="M", mode="memory", form="register_disp", reg="XWA", disp=-0x8000)]),
	(0x200029, "8a8021", "ld A,(XDE+0x80)", "normal", None, None, 0x8A, 0x21, 8,
		[dict(kind="C8"), dict(kind="M", mode="memory", form="register_disp", reg="XDE", disp=-0x80)]),
	(0x20002C, "c4e921", "ld A,(-XDE)", "normal", None, None, 0xC4, 0x21, 8,
		[dict(kind="C8"), dict(kind="M", mode="memory", form="predecrement", reg="XDE", disp=2)]),
	(0x20002F, "c5f221", "ld A,(XIX+)", "normal", None, None, 0xC5, 0x21, 8,
		[dict(kind="C8"), dict(kind="M", mode="memory", form="postincrement", reg="XIX", disp=4)]),
	(0x200032, "c303e4e121", "ld A,(XBC+W)", "normal", None, None, 0xC3, 0x21, 8,
		[dict(kind="C8"), dict(kind="M", mode="memory", form="register_register", reg="XBC", index="W")]),
	(0x200037, "c307f0e421", "ld A,(XIX+BC)", "normal", None, None, 0xC3, 0x21, 8,
		[dict(kind="C8"), dict(kind="M", mode="memory", form="register_register", reg="XIX", index="BC")]),
	(0x20003C, "c90355", "ld A,SC1CR", "normal", None, None, 0xC9, 0x03, 8,
		[dict(kind="R", mode="register", reg="A", size=8), dict(kind="I8", mode="immediate", value=0x55, size=8)]),
	(0x20003F, "c7e40355", "ld C,SC1CR", "normal", None, None, 0xC7, 0x03, 8,
		[dict(kind="R", mode="register", reg="C", size=8), dict(kind="I8", value=0x55, text="SC1CR")]),
	(0x200043, "e82e1c", "ldc DMAD3,XWA", "normal", None, None, 0xE8, 0x2E, 32,
		[dict(kind="CR32", mode="control_register", value=0x1C, size=32, text="DMAD3"),
		 dict(kind="R", mode="register", reg="XWA", size=32)]),
	(0x200046, "082005", "ld (TRUN),0x05", "normal", None, None, None, 0x08, 0,
		[dict(kind="M8", mode="memory", form="absolute", value=0x20, text="(TRUN)"),
		 dict(kind="I8", mode="immediate", value=5)]),
	(0x200049, "f8", "swi 0", "call", None, None, None, 0xF8, 0, [dict(kind="I3", mode="immediate", value=0)]),
	(0x20004A, "00", "nop", "normal", None, None, None, 0x00, 0, []),
	(0x20004B, "1f", "db", "invalid", None, None, None, 0x1F, 0, []),
	(0x20004C, "ca1cfe", "djnz B,0x20004d", "branch", 0x20004D, None, 0xCA, 0x1C, 8,
		[dict(kind="R", mode="register", reg="B", size=8), dict(kind="D8", mode="relative", value=0x20004D)]),
	(0x20004F, "d9033412", "ld BC,0x1234", "normal", None, None, 0xD9, 0x03, 16,
		[dict(kind="R", mode="register", reg="BC", size=16), dict(kind="I16", mode="immediate", value=0x1234, size=16)]),
	(0x200052, "e321", "ld XWA,(XWA)", "normal", None, None, 0xE3, 0x21, 32, None),
]

for address, code, text, flow, target, condition, prefix, opcode, size, operands in CASES:
	data = bytes.fromhex(code) + bytes(16)

	class At:
		"""The case's bytes at its address."""

		def r8(self, a, base=address, data=data):
			return data[(a - base) & 0xFFFFFFFF] if 0 <= (a - base) < len(data) else 0

	try:
		ins = dis.decode(At(), address, dis.TMP95C061)
	except Exception as error:
		failures.append(f"{code}: decode raised {type(error).__name__}: {error}")
		continue
	if code == "e321":    # E3 21 reads a code byte: only the size and prefix are checked here
		expect(f"{code} size", ins.size, size)
		expect(f"{code} prefix", ins.prefix, prefix)
		continue
	expect(f"{code} text", ins.text, text)
	expect(f"{code} length", ins.length, len(bytes.fromhex(code)))
	expect(f"{code} address", ins.address, address)
	expect(f"{code} flow", ins.flow, flow)
	expect(f"{code} target", ins.target, target)
	expect(f"{code} condition", ins.condition, condition)
	expect(f"{code} prefix", ins.prefix, prefix)
	expect(f"{code} opcode", ins.opcode, opcode)
	expect(f"{code} size", ins.size, size)
	expect(f"{code} mnemonic", ins.mnemonic, text.split(" ")[0])
	if operands is not None:
		expect(f"{code} operand count", len(ins.operands), len(operands))
		for number, (got, wanted) in enumerate(zip(ins.operands, operands)):
			for field, value in wanted.items():
				expect(f"{code} operand {number + 1} {field}", getattr(got, field, "<missing>"), value)

no_names = dis.decode(dis.FlatMemory(bytes.fromhex("e82e1c") + bytes(13), 15), 0, dis.NO_NAMES)
expect("e82e1c with no names", no_names.text, "ldc unknown,XWA")

no_names = dis.decode(dis.FlatMemory(bytes.fromhex("e82e1c") + bytes(13), 15), 0, dis.NO_NAMES)
expect("e82e1c with no names", no_names.text, "ldc unknown,XWA")

if failures:
	print(f"{len(failures)} structured fields wrong:")
	print("\n".join(failures))
	sys.exit(1)
print(f"{len(CASES) + 1} cases: the structured fields right")
