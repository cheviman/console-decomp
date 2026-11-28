# license:BSD-3-Clause
# copyright-holders:Wilbert Pol, Felipe Sanches, Sebastian Toyos
"""
Name:        disassembler.py
Description: TLCS-900/H instruction decoder with structured operands
Version:     0.1.0
Created:     27-11-2026
Modified:    27-11-2026
Author:      Sebastian Toyos

Ported from MAME src/devices/cpu/tlcs900/dasm900.cpp. The text and the length of every instruction are MAME's
exactly, its names for the TMP95C061's registers included (TMP95C061; NO_NAMES is dasm900 with none):
ngp/reference/compare_tlcs900_with_mame.py runs MAME's own (oracle_tlcs900) and diffs both at every offset of an
image of every opcode after every form that leads to it, of the console's BIOS and of a game's cartridge. On top
of the text, every instruction carries its decoded operands and control flow, which is what the tools that work
with the program use: Operand's mode, form, reg, index, disp and value say what the core computes (900tbl.hxx
op_80-op_F0), where MAME's text does not (a displacement after 88-BF is signed, MAME prints it unsigned).

The tables keep MAME's entries. In them the mnemonics 80-F0, oC8 and oD8 of the first byte's table are its prefixes,
which select the second byte's table. The operands are MAME's e_operand kinds. The address forms come from the
prefix bytes, as the core computes them in 900tbl.hxx op_80-op_F0.

Control flow:
- JP, JR and JRL with a condition (NZ, Z, NC, C, PO, PE, P, M, T, F, ...) carry it in Instruction.condition.
  A conditional jump is a branch; T is a jump; F is normal; DJNZ is a branch too, with no condition code.
- A conditional call is still a call: execution comes back to the next instruction either way. F is normal.
- RET cc is a branch-like return: flow FLOW_BRANCH, no target. T is FLOW_RETURN, F is FLOW_NORMAL.
  RET, RETD and RETI are FLOW_RETURN.
- SWI is a call to the interrupt vector. SCC sets the condition but its flow is normal.
- Everything else is normal.
"""
from dataclasses import dataclass, field
from . import tables

FLOW_NORMAL = "normal"
FLOW_JUMP = "jump"
FLOW_BRANCH = "branch"
FLOW_CALL = "call"
FLOW_RETURN = "return"
FLOW_INVALID = "invalid"


PREFIX_NAMES = frozenset(("80", "88", "90", "98", "A0", "A8", "B0", "B8", "C0", "oC8", "D0", "oD8", "E0", "E8", "F0"))

PREFIX_TABLES = {
	"80": tables.MNEMONIC_80, "88": tables.MNEMONIC_88, "90": tables.MNEMONIC_90, "98": tables.MNEMONIC_98,
	"A0": tables.MNEMONIC_A0, "A8": tables.MNEMONIC_A0, "B0": tables.MNEMONIC_B0, "B8": tables.MNEMONIC_B8,
	"C0": tables.MNEMONIC_C0, "oC8": tables.MNEMONIC_C8, "D0": tables.MNEMONIC_D0, "oD8": tables.MNEMONIC_D8,
	"E0": tables.MNEMONIC_E0, "E8": tables.MNEMONIC_E8, "F0": tables.MNEMONIC_F0,
}


def _prefix_size(byte):
	"""The width the prefix gives, by the byte's range (0x80-0xF7); 0 for no prefix."""
	if byte < 0x80 or byte > 0xF7:
		return 0
	high = (byte >> 4) & 0x0F
	if high in (0x08, 0x0C):
		return 8
	if high in (0x09, 0x0D):
		return 16
	if high in (0x0A, 0x0E):
		return 32
	return 0


@dataclass(slots=True, frozen=True)
class Names:
	"""MAME's m_symbols and m_cr_symbols."""
	addresses: dict
	control_registers: dict

NO_NAMES = Names({}, {})
TMP95C061 = Names(tables.TMP95C061_NAMES, tables.TMP95C061_CONTROL_REGISTERS)


@dataclass(slots=True)
class Operand:
	"""A decoded operand.
	kind          the table's operand kind: A, C8, C16, C32, MC16, CC, CR8, CR16, CR32, D8, D16, F, I3, I8, I16,
	              I24, I32, M, M8, M16, R, SR
	text          what MAME writes for this operand, without the " " or "," before it
	mode          register, condition, control_register, immediate, relative, memory, address
	form          for a memory or address operand: register, register_disp, absolute, register_register,
	              pc_disp, predecrement, postincrement, unknown
	size          bits of a register, an immediate or a control register
	reg           a register's name as MAME writes it; the base register of a memory or address form
	index         register_register: the index register's name
	disp          signed displacement (register_disp, pc_disp); the step of predecrement / postincrement
	value         immediate; absolute address; target of D8/D16; condition number; CR encoding
	"""
	kind: str
	text: str
	mode: str
	form: str = ""
	size: int = 0
	reg: str = ""
	index: str = ""
	disp: int = 0
	value: int = 0


@dataclass(slots=True)
class Instruction:
	"""A decoded instruction: MAME's text and length, its operands, and how execution goes on after it.
	prefix        the first byte when MNEMONIC gives a prefix, None otherwise
	opcode        the byte that selected the entry: the first byte with no prefix, else the last before the operands
	size          the width the prefix gives: 8 (80-8F, C0-C5, C7-CF), 16 (90-9F, D0-D5, D7-DF), 32 (A0-AF, E0-E5,
	              E7-EF), 0 (B0-BF, F0-F5, no prefix)
	target        the fixed target of a jump, branch or call; condition, the COND name of a CC operand
	"""
	address: int
	length: int
	mnemonic: str
	text: str
	flow: str
	operands: list = field(default_factory=list)
	target: int | None = None
	condition: str | None = None
	prefix: int | None = None
	opcode: int = 0
	size: int = 0


class FlatMemory:
	"""Little-endian reads from a byte block; addresses are wrapped with a mask."""
	def __init__(self, data, mask):
		self.data = data
		self.mask = mask

	def r8(self, address):
		return self.data[address & self.mask]


def _address(value, size, names):
	"""MAME's address(): a symbol name when there is one, else a hex constant of size/4 digits."""
	name = names.addresses.get(value)
	if name is not None:
		return name
	return "0x%0*x" % (size // 4, value)


def _cr_name(size, encoding, names):
	"""MAME's cr_name(): a control register name when there is one, else None."""
	return names.control_registers.get((size, encoding))


def _s8(value):
	return value - 0x100 if value & 0x80 else value


def _s16(value):
	return value - 0x10000 if value & 0x8000 else value


def _prefix(mem, pos, first, names):
	"""MAME's first switch: read the prefix's bytes and the opcode byte.
	Returns (table, buf, info, pos, opcode, size)."""
	prefix_name = tables.MNEMONIC[first][0]
	table = PREFIX_TABLES[prefix_name]
	size = _prefix_size(first)
	info = {"mode": "", "form": "", "reg": "", "index": "", "disp": 0, "value": 0, "size": size, "buf": ""}

	# Register families: 80, 88, 90, 98, A0, A8, B0, B8
	if prefix_name in ("80", "88", "90", "98", "A0", "A8", "B0", "B8"):
		reg = tables.REG32[first & 0x07]
		if first & 0x08:
			imm = mem.r8(pos)
			pos += 1
			buf = "%s+0x%02x" % (reg, imm)
			info["mode"] = "memory"
			info["form"] = "register_disp"
			info["reg"] = reg
			info["disp"] = _s8(imm)
		else:
			buf = reg
			info["mode"] = "memory"
			info["form"] = "register"
			info["reg"] = reg
		info["buf"] = buf
		opcode = mem.r8(pos)
		pos += 1
		return table, buf, info, pos, opcode, size

	# Memory families: C0, D0, E0, F0
	if prefix_name in ("C0", "D0", "E0", "F0"):
		mode = first & 0x07
		info["mode"] = "memory"

		if mode == 0x00:
			imm = mem.r8(pos)
			pos += 1
			buf = _address(imm, 8, names)
			info["form"] = "absolute"
			info["value"] = imm
		elif mode == 0x01:
			imm = mem.r8(pos) | (mem.r8(pos + 1) << 8)
			pos += 2
			buf = _address(imm, 16, names)
			info["form"] = "absolute"
			info["value"] = imm
		elif mode == 0x02:
			imm = mem.r8(pos) | (mem.r8(pos + 1) << 8) | (mem.r8(pos + 2) << 16)
			pos += 3
			buf = "0x%06x" % imm
			info["form"] = "absolute"
			info["value"] = imm
		elif mode == 0x03:
			imm = mem.r8(pos)
			pos += 1
			lo = imm & 0x03
			if lo == 0x00:
				buf = tables.ALLREG32[imm]
				info["form"] = "register"
				info["reg"] = buf
			elif lo == 0x01:
				reg = tables.ALLREG32[imm]
				disp = mem.r8(pos) | (mem.r8(pos + 1) << 8)
				pos += 2
				buf = "%s+0x%04x" % (reg, disp)
				info["form"] = "register_disp"
				info["reg"] = reg
				info["disp"] = _s16(disp)
			elif lo == 0x02:
				buf = "unknown"
				info["form"] = "unknown"
			elif lo == 0x03:
				if imm == 0x03:
					r = mem.r8(pos)
					i = mem.r8(pos + 1)
					pos += 2
					reg = tables.ALLREG32[r]
					idx = tables.ALLREG8[i]
					buf = "%s+%s" % (reg, idx)
					info["form"] = "register_register"
					info["reg"] = reg
					info["index"] = idx
				elif imm == 0x07:
					r = mem.r8(pos)
					i = mem.r8(pos + 1)
					pos += 2
					reg = tables.ALLREG32[r]
					idx = tables.ALLREG16[i]
					buf = "%s+%s" % (reg, idx)
					info["form"] = "register_register"
					info["reg"] = reg
					info["index"] = idx
				elif imm == 0x13:
					disp = mem.r8(pos) | (mem.r8(pos + 1) << 8)
					pos += 2
					target = (pos + _s16(disp)) & 0xFFFFFFFF
					buf = "0x%06x" % target
					info["form"] = "pc_disp"
					info["disp"] = _s16(disp)
					info["value"] = target
				else:
					buf = ""
					info["form"] = "unknown"
		elif mode == 0x04:
			imm = mem.r8(pos)
			pos += 1
			reg = tables.ALLREG32[imm]
			buf = "-%s" % reg
			info["form"] = "predecrement"
			info["reg"] = reg
			info["disp"] = 1 << (imm & 3)
		elif mode == 0x05:
			imm = mem.r8(pos)
			pos += 1
			reg = tables.ALLREG32[imm]
			buf = "%s+" % reg
			info["form"] = "postincrement"
			info["reg"] = reg
			info["disp"] = 1 << (imm & 3)

		info["buf"] = buf
		opcode = mem.r8(pos)
		pos += 1
		return table, buf, info, pos, opcode, size

	# Register operand families: oC8, oD8, E8
	if prefix_name in ("oC8", "oD8", "E8"):
		if first & 0x08:
			if prefix_name == "oC8":
				reg = tables.REG8[first & 0x07]
			elif prefix_name == "oD8":
				reg = tables.REG16[first & 0x07]
			else:
				reg = tables.REG32[first & 0x07]
			buf = reg
			info["mode"] = "register"
			info["reg"] = reg
		else:
			imm = mem.r8(pos)
			pos += 1
			if prefix_name == "oC8":
				reg = tables.ALLREG8[imm]
			elif prefix_name == "oD8":
				reg = tables.ALLREG16[imm]
			else:
				reg = tables.ALLREG32[imm]
			buf = reg
			info["mode"] = "register"
			info["reg"] = reg
		info["buf"] = buf
		opcode = mem.r8(pos)
		pos += 1
		return table, buf, info, pos, opcode, size


def _operand(mem, pos, kind, op, mnemonic, prefix_info, names):
	"""Read the bytes of an operand and build its Operand, as MAME's switches do.
	Returns (Operand, new_pos)."""
	if kind == "A":
		return Operand("A", "A", "register", reg="A", size=8), pos
	if kind == "C8":
		reg = tables.REG8[op & 0x07]
		return Operand("C8", reg, "register", reg=reg, size=8), pos
	if kind == "C16":
		reg = tables.REG16[op & 0x07]
		return Operand("C16", reg, "register", reg=reg, size=16), pos
	if kind == "C32":
		reg = tables.REG32[op & 0x07]
		return Operand("C32", reg, "register", reg=reg, size=32), pos
	if kind == "MC16":
		reg = tables.MULREG16[op & 0x07]
		return Operand("MC16", reg, "register", reg=reg, size=16), pos
	if kind == "CC":
		cond = tables.COND[op & 0x0F]
		return Operand("CC", cond, "condition", value=op & 0x0F), pos
	if kind == "CR8":
		imm = mem.r8(pos)
		pos += 1
		name = _cr_name(8, imm, names)
		return Operand("CR8", name if name else "unknown", "control_register", value=imm, size=8), pos
	if kind == "CR16":
		imm = mem.r8(pos)
		pos += 1
		name = _cr_name(16, imm, names)
		return Operand("CR16", name if name else "unknown", "control_register", value=imm, size=16), pos
	if kind == "CR32":
		imm = mem.r8(pos)
		pos += 1
		name = _cr_name(32, imm, names)
		return Operand("CR32", name if name else "unknown", "control_register", value=imm, size=32), pos
	if kind == "D8":
		imm = mem.r8(pos)
		pos += 1
		target = (pos + _s8(imm)) & 0xFFFFFF
		return Operand("D8", "0x%06x" % target, "relative", value=target, size=8), pos
	if kind == "D16":
		imm = mem.r8(pos) | (mem.r8(pos + 1) << 8)
		pos += 2
		target = (pos + _s16(imm)) & 0xFFFFFF
		return Operand("D16", "0x%06x" % target, "relative", value=target, size=16), pos
	if kind == "F":
		return Operand("F", "F", "register", reg="F"), pos
	if kind == "I3":
		return Operand("I3", str(op & 0x07), "immediate", value=op & 0x07, size=3), pos
	if kind == "I8":
		imm = mem.r8(pos)
		pos += 1
		return Operand("I8", _address(imm, 8, names), "immediate", value=imm, size=8), pos
	if kind == "I16":
		imm = mem.r8(pos) | (mem.r8(pos + 1) << 8)
		pos += 2
		return Operand("I16", _address(imm, 16, names), "immediate", value=imm, size=16), pos
	if kind == "I24":
		imm = mem.r8(pos) | (mem.r8(pos + 1) << 8) | (mem.r8(pos + 2) << 16)
		pos += 3
		return Operand("I24", "0x%06x" % imm, "immediate", value=imm, size=24), pos
	if kind == "I32":
		imm = (mem.r8(pos) | (mem.r8(pos + 1) << 8) | (mem.r8(pos + 2) << 16) | (mem.r8(pos + 3) << 24)) & 0xFFFFFFFF
		pos += 4
		return Operand("I32", "0x%08x" % imm, "immediate", value=imm, size=32), pos
	if kind == "M8":
		imm = mem.r8(pos)
		pos += 1
		return Operand("M8", "(%s)" % _address(imm, 8, names), "memory", form="absolute", value=imm, size=8), pos
	if kind == "M16":
		imm = mem.r8(pos) | (mem.r8(pos + 1) << 8)
		pos += 2
		return Operand("M16", "(%s)" % _address(imm, 16, names), "memory", form="absolute", value=imm, size=16), pos
	if kind == "R":
		reg = prefix_info.get("reg", "")
		sz = prefix_info.get("size", 0)
		return Operand("R", reg, "register", reg=reg, size=sz), pos
	if kind == "SR":
		return Operand("SR", "SR", "register", reg="SR"), pos
	if kind == "M":
		buf = prefix_info.get("buf", "")
		form = prefix_info.get("form", "")
		reg = prefix_info.get("reg", "")
		index = prefix_info.get("index", "")
		disp = prefix_info.get("disp", 0)
		value = prefix_info.get("value", 0)
		sz = prefix_info.get("size", 0)

		if mnemonic in ("CALL", "JP", "LDA"):
			text = buf
			op_mode = "address"
		else:
			text = "(%s)" % buf
			op_mode = "memory"

		return Operand("M", text, op_mode, form=form, reg=reg, index=index, disp=disp, value=value, size=sz), pos

	return None, pos


def decode(mem, address, names=TMP95C061):
	"""Decode one instruction at address."""
	pos = address
	op = mem.r8(pos)
	pos += 1

	entry = tables.MNEMONIC[op]
	mnemonic_name = entry[0]

	prefix = None
	prefix_info = {}
	buf = ""
	size = 0
	opcode = op

	if mnemonic_name in PREFIX_NAMES:
		prefix = op
		table, buf, prefix_info, pos, opcode, size = _prefix(mem, pos, op, names)
		entry = table[opcode]
		mnemonic_name = entry[0]

	operand1_kind = entry[1]
	operand2_kind = entry[2]

	# Build operands
	operands = []
	if operand1_kind != "NONE":
		op1, pos = _operand(mem, pos, operand1_kind, opcode, mnemonic_name, prefix_info, names)
		if op1:
			operands.append(op1)
	if operand2_kind != "NONE":
		op2, pos = _operand(mem, pos, operand2_kind, opcode, mnemonic_name, prefix_info, names)
		if op2:
			operands.append(op2)

	# Build text
	mnemonic_text = tables.MNEMONIC_TEXT[mnemonic_name]
	text = mnemonic_text
	if operands:
		if operands[0].kind == "I32":
			text += operands[0].text
		else:
			text += " " + operands[0].text
		if len(operands) > 1:
			if operands[1].kind == "F":
				text += ",F'"
			else:
				text += "," + operands[1].text

	# Determine flow, target, condition
	flow = FLOW_NORMAL
	target = None
	condition = None

	if mnemonic_name == "DB":
		flow = FLOW_INVALID
	elif mnemonic_name in ("JP", "JR", "JRL"):
		if operand1_kind == "CC":
			condition = tables.COND[opcode & 0x0F]
			if condition == "T":
				flow = FLOW_JUMP
			elif condition == "F":
				flow = FLOW_NORMAL
			else:
				flow = FLOW_BRANCH
		else:
			flow = FLOW_JUMP

		if mnemonic_name in ("JR", "JRL"):
			for opnd in operands:
				if opnd.kind in ("D8", "D16"):
					target = opnd.value
		elif mnemonic_name == "JP":
			for opnd in operands:
				if opnd.kind == "M":
					if opnd.form in ("absolute", "pc_disp"):
						target = opnd.value
				elif opnd.kind in ("I16", "I24"):
					target = opnd.value
	elif mnemonic_name in ("CALL", "CALR"):
		if operand1_kind == "CC":
			condition = tables.COND[opcode & 0x0F]
			if condition == "F":
				flow = FLOW_NORMAL
			else:
				flow = FLOW_CALL
		else:
			flow = FLOW_CALL

		for opnd in operands:
			if opnd.kind == "M":
				if opnd.form in ("absolute", "pc_disp"):
					target = opnd.value
			elif opnd.kind in ("I16", "I24", "D16"):
				target = opnd.value
	elif mnemonic_name == "RET":
		if operand1_kind == "CC":
			condition = tables.COND[opcode & 0x0F]
			if condition == "T":
				flow = FLOW_RETURN
			elif condition == "F":
				flow = FLOW_NORMAL
			else:
				flow = FLOW_BRANCH
		else:
			flow = FLOW_RETURN
	elif mnemonic_name in ("RETD", "RETI"):
		flow = FLOW_RETURN
	elif mnemonic_name == "DJNZ":
		flow = FLOW_BRANCH
		for opnd in operands:
			if opnd.kind == "D8":
				target = opnd.value
	elif mnemonic_name == "SWI":
		flow = FLOW_CALL
	elif mnemonic_name == "SCC":
		if operand1_kind == "CC":
			condition = tables.COND[opcode & 0x0F]
		flow = FLOW_NORMAL

	length = pos - address

	return Instruction(
		address=address,
		length=length,
		mnemonic=mnemonic_text,
		text=text,
		flow=flow,
		operands=operands,
		target=target,
		condition=condition,
		prefix=prefix,
		opcode=opcode,
		size=size
	)
