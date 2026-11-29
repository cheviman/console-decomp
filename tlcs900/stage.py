# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        stage.py
Description: MAME 0.289's TLCS-900/H decode, staged: what it works out from an instruction's bytes, at
             translate time, and the C of what depends on the CPU's state when it runs
Version:     0.1.0
Created:     28-11-2026
Modified:    28-11-2026
Author:      Sebastian Toyos

Written from tlcs900/mame/900tbl.hxx (prepare_operands and the prefix handlers op_80 to op_F0, oC8 and oD8) and
tlcs900.cpp's execute_run, statement for statement, with tlcs900h_device's tables (900htbl.hxx) and cycle
counts: RDOP is the program's next byte, m_op and m_pc.d are known here, and every write of the CPU's fields
(c->ea2, c->imm1, c->p1_reg8...) is a C statement with what is known written as a constant; a register is
reached at run time by MAME's accessor (tl_get_reg32_current and the others, ngp/tlcs900.h), whose bank only
the run knows. The instruction's operation is then a call of its handler (ngp/runtime/src/tlcs900.c), with
m_pc.d and m_op as MAME's are when it runs, and MAME's cycles added after it. m_pc.d is the C's c->pc.d plus
what the decode has read, never a constant: a jump through a register leaves its high byte as the register had
it (MAME fetches through the 24 bits, but keeps the 32: a CALL pushes them), as the game's 3-byte pointers read
as longs do (TribytePtr loc_3E2A87, the boss 4 and 5's). Every RDOP fills the prefetch
queue and the first one clears m_prefetch_clear: the C starts by clearing it.
"""
import re
from pathlib import Path

TABLES_SOURCE = Path(__file__).resolve().parent / "mame" / "900htbl.hxx"

# tlcs900h_device's cycle counts (tlcs900.h)
MEM_INDEX = 1
MEM_ABSOLUTE_8, MEM_ABSOLUTE_16, MEM_ABSOLUTE_24 = 1, 2, 3
MEM_GPR_INDIRECT, MEM_GPR_INDEX, MEM_GPR_REG_INDEX, MEM_INDIRECT_PREPOST = 1, 3, 3, 1

PREFIXES = {"op_80", "op_88", "op_90", "op_98", "op_A0", "op_A8", "op_B0", "op_B8", "op_C0", "oC8", "op_D0",
	"oD8", "op_E0", "op_E8", "op_F0"}

# the control registers (LDC): prepare_operands' p_CR8, p_CR16 and p_CR32, by their number
CR8 = {0x22: "dmam[0].b.l", 0x26: "dmam[1].b.l", 0x2a: "dmam[2].b.l", 0x2e: "dmam[3].b.l",
	0x42: "dmam[0].b.l", 0x46: "dmam[1].b.l", 0x4a: "dmam[2].b.l", 0x4e: "dmam[3].b.l"}
CR16 = {0x20: "dmac[0].w.l", 0x24: "dmac[1].w.l", 0x28: "dmac[2].w.l", 0x2c: "dmac[3].w.l",
	0x40: "dmac[0].w.l", 0x44: "dmac[1].w.l", 0x48: "dmac[2].w.l", 0x4c: "dmac[3].w.l"}
CR32 = {0x00: "dmas[0].d", 0x04: "dmas[1].d", 0x08: "dmas[2].d", 0x0c: "dmas[3].d",
	0x10: "dmad[0].d", 0x14: "dmad[1].d", 0x18: "dmad[2].d", 0x1c: "dmad[3].d",
	0x20: "dmad[0].d", 0x24: "dmad[1].d", 0x28: "dmad[2].d", 0x2c: "dmad[3].d"}


def load_tables(path=TABLES_SOURCE):
	"""900htbl.hxx's tables: {'main', '80', ..., 'f0': [(handler, operand1, operand2, cycles)] * 256}."""
	text = path.read_text(encoding="utf-8")
	tables = {}
	entry = re.compile(r"\{\s*&tlcs900h_device::(\w+),\s*(\w+),\s*(\w+),\s*(-?\d+)\s*\}")
	for match in re.finditer(r"s_mnemonic(_\w+)?\[256\]\s*=\s*\{(.*?)\n\};", text, re.S):
		name = match.group(1)[1:] if match.group(1) else "main"
		rows = [(m.group(1), 0 if m.group(2) == "0" else m.group(2), 0 if m.group(3) == "0" else m.group(3),
			int(m.group(4))) for m in entry.finditer(match.group(2))]
		if len(rows) != 256:
			raise SystemExit(f"{path.name}: s_mnemonic_{name} has {len(rows)} entries")
		tables[name] = rows
	return tables


def signed8(value):
	return value - 0x100 if value & 0x80 else value


def signed16(value):
	return value - 0x10000 if value & 0x8000 else value


class Stage:
	"""One instruction staged: run() reads its bytes from 'address' and leaves its C in lines."""

	def __init__(self, read_byte, address, tables):
		self.read_byte = read_byte
		self.address = address
		self.tables = tables
		self.pc = address
		self.op = 0
		self.lines = ["c->prefetch_clear = false;"]
		self.handler = None

	def rdop(self):
		value = self.read_byte(self.pc)
		self.pc += 1
		return value

	def emit(self, text):
		self.lines.append(text)

	def relative(self, value):
		"""MAME's m_pc.d + something, where m_pc.d is the instruction's start plus what the decode read: the C on
		c->pc.d (the start, whose high byte a jump through a register may have left set: MAME keeps it)."""
		offset = (value - self.address) & 0xFFFFFFFF
		return f"c->pc.d + 0x{offset:X}u" if offset < 0x80000000 else f"c->pc.d - 0x{0x100000000 - offset:X}u"

	def cycles(self, count):
		if count:
			self.emit(f"c->cycles += {count};")

	def run(self):
		self.op = self.rdop()
		inst = self.tables["main"][self.op]
		self.prepare_operands(inst)
		self.call(inst)
		return self

	def call(self, inst):
		handler = inst[0]
		if handler in PREFIXES:
			getattr(self, handler)()
		elif handler == "op_LDX":
			# its own bytes: RDOP(); a = RDOP(); RDOP(); b = RDOP(); RDOP(); WRMEM(a, b);
			self.rdop()
			a = self.rdop()
			self.rdop()
			b = self.rdop()
			self.rdop()
			self.handler = handler
			self.emit(f"c->pc.d += {self.pc - self.address};")
			self.emit(f"c->op = 0x{self.op:02X};")
			self.emit(f"tl_WRMEM(c, 0x{a:02X}, 0x{b:02X});")
		else:
			self.handler = handler
			self.emit(f"c->pc.d += {self.pc - self.address};")
			self.emit(f"c->op = 0x{self.op:02X};")
			self.emit(f"tl_{handler}(c);")
		self.cycles(inst[3])

	# ---- prepare_operands ----

	def control(self, table, which, width):
		number = self.rdop()
		self.emit(f"c->imm1.d = 0x{number:02X};")
		place = table.get(number, {8: "dummy.b.l", 16: "dummy.w.l", 32: "dummy.d"}[width])
		self.emit(f"c->p{which}_reg{width} = &c->{place};")

	def prepare_operands(self, inst):
		op = self.op
		kind = inst[1]
		if kind == "p_A":
			self.emit("c->p1_reg8 = &c->xwa[c->regbank].b.l;")
		elif kind == "p_F":
			self.emit("c->p1_reg8 = &c->sr.b.l;")
		elif kind == "p_SR":
			self.emit("c->p1_reg16 = &c->sr.w.l;")
		elif kind == "p_C8":
			self.emit(f"c->p1_reg8 = tl_get_reg8_current(c, 0x{op:02X});")
		elif kind == "p_C16":
			self.emit(f"c->p1_reg16 = tl_get_reg16_current(c, 0x{op:02X});")
		elif kind == "p_MC16":
			self.emit(f"c->p1_reg16 = tl_get_reg16_current(c, 0x{(op >> 1) & 0x03:02X});")
		elif kind == "p_C32":
			self.emit(f"c->p1_reg32 = tl_get_reg32_current(c, 0x{op:02X});")
		elif kind == "p_CR8":
			self.control(CR8, 1, 8)
		elif kind == "p_CR16":
			self.control(CR16, 1, 16)
		elif kind == "p_CR32":
			self.control(CR32, 1, 32)
		elif kind == "p_D8":
			value = self.rdop()
			self.emit(f"c->ea1.d = {self.relative(self.pc + signed8(value))};")
		elif kind == "p_D16":
			value = self.rdop()
			value |= self.rdop() << 8
			self.emit(f"c->ea1.d = {self.relative(self.pc + signed16(value))};")
		elif kind == "p_I3":
			self.emit(f"c->imm1.d = 0x{op & 0x07:X};")
		elif kind == "p_I8":
			self.emit(f"c->imm1.d = 0x{self.rdop():02X};")
		elif kind == "p_I16":
			value = self.rdop()
			value |= self.rdop() << 8
			self.emit(f"c->imm1.d = 0x{value:04X};")
		elif kind == "p_I24":
			value = self.rdop()
			value |= self.rdop() << 8
			value |= self.rdop() << 16
			self.emit(f"c->imm1.d = 0x{value:06X};")
		elif kind == "p_I32":
			value = self.rdop()
			value |= self.rdop() << 8
			value |= self.rdop() << 16
			value |= self.rdop() << 24
			self.emit(f"c->imm1.d = 0x{value:08X};")
		elif kind == "p_M":
			self.emit("c->ea1.d = c->ea2.d;")
		elif kind == "p_M8":
			self.emit(f"c->ea1.d = 0x{self.rdop():02X};")
		elif kind == "p_M16":
			value = self.rdop()
			value |= self.rdop() << 8
			self.emit(f"c->ea1.d = 0x{value:04X};")
		elif kind == "p_R":
			self.emit("c->p1_reg8 = c->p2_reg8;")
			self.emit("c->p1_reg16 = c->p2_reg16;")
			self.emit("c->p1_reg32 = c->p2_reg32;")
		elif kind not in (0, "p_CC"):
			raise ValueError(f"{self.address:06X}: operand 1 {kind}")

		kind = inst[2]
		if kind == "p_A":
			self.emit("c->p2_reg8 = &c->xwa[c->regbank].b.l;")
		elif kind == "p_F":
			self.emit("c->p2_reg8 = &c->f2.b.l;")
		elif kind == "p_SR":
			self.emit("c->p2_reg16 = &c->sr.w.l;")
		elif kind == "p_C8":
			self.emit(f"c->p2_reg8 = tl_get_reg8_current(c, 0x{op:02X});")
		elif kind == "p_C16":
			self.emit(f"c->p2_reg16 = tl_get_reg16_current(c, 0x{op:02X});")
		elif kind == "p_C32":
			self.emit(f"c->p2_reg32 = tl_get_reg32_current(c, 0x{op:02X});")
		elif kind == "p_CR8":
			self.control(CR8, 2, 8)
		elif kind == "p_CR16":
			self.control(CR16, 2, 16)
		elif kind == "p_CR32":
			self.control(CR32, 2, 32)
		elif kind == "p_D8":
			value = self.rdop()
			self.emit(f"c->ea2.d = {self.relative(self.pc + signed8(value))};")
		elif kind == "p_D16":
			value = self.rdop()
			value |= self.rdop() << 8
			self.emit(f"c->ea2.d = {self.relative(self.pc + signed16(value))};")
		elif kind == "p_I3":
			self.emit(f"c->imm2.d = 0x{op & 0x07:X};")
		elif kind == "p_I8":
			self.emit(f"c->imm2.d = 0x{self.rdop():02X};")
		elif kind == "p_I16":
			value = self.rdop()
			value |= self.rdop() << 8
			self.emit(f"c->imm2.d = 0x{value:04X};")
		elif kind == "p_I32":
			value = self.rdop()
			value |= self.rdop() << 8
			value |= self.rdop() << 16
			value |= self.rdop() << 24
			self.emit(f"c->imm2.d = 0x{value:08X};")
		elif kind == "p_M8":
			self.emit(f"c->ea2.d = 0x{self.rdop():02X};")
		elif kind == "p_M16":
			value = self.rdop()
			value |= self.rdop() << 8
			self.emit(f"c->ea2.d = 0x{value:04X};")
		elif kind not in (0, "p_CC", "p_M", "p_R", "p_I24", "p_MC16"):
			raise ValueError(f"{self.address:06X}: operand 2 {kind}")

	# ---- the prefix handlers ----

	def register_source(self, table, index, pointers):
		"""op_80 to op_B8: (r32) or (r32 + d8)."""
		if pointers:
			# For CPI/CPIR/CPD/CPDR/LDI/LDD/LDIR/LDDR operations
			self.emit(f"c->p1_reg32 = tl_get_reg32_current(c, 0x{(self.op - 1) & 0xFF:02X});")
			self.emit(f"c->p2_reg32 = tl_get_reg32_current(c, 0x{self.op:02X});")
		self.emit(f"c->ea2.d = *tl_get_reg32_current(c, 0x{self.op:02X});")
		if index:
			self.op = self.rdop()
			self.emit(f"c->ea2.d += {signed8(self.op)};")
			self.cycles(MEM_INDEX)
		self.op = self.rdop()
		inst = self.tables[table][self.op]
		self.prepare_operands(inst)
		self.call(inst)

	def op_80(self):
		self.register_source("80", False, True)

	def op_88(self):
		self.register_source("80", True, True)

	def op_90(self):
		self.register_source("90", False, True)

	def op_98(self):
		self.register_source("98", True, False)

	def op_A0(self):
		self.register_source("a0", False, False)

	def op_A8(self):
		self.register_source("a0", True, False)

	def op_B0(self):
		self.register_source("b0", False, False)

	def op_B8(self):
		self.register_source("b8", True, False)

	def memory(self, table):
		"""op_C0, op_D0, op_E0, op_F0: the memory forms, the same in the four for the TLCS-900/H's cycles."""
		mode = self.op & 0x07
		if mode == 0x00:  # (n)
			self.emit(f"c->ea2.d = 0x{self.rdop():02X};")
			self.cycles(MEM_ABSOLUTE_8)
		elif mode == 0x01:  # (nn)
			value = self.rdop()
			value |= self.rdop() << 8
			self.emit(f"c->ea2.d = 0x{value:04X};")
			self.cycles(MEM_ABSOLUTE_16)
		elif mode == 0x02:  # (nnn)
			value = self.rdop()
			value |= self.rdop() << 8
			value |= self.rdop() << 16
			self.emit(f"c->ea2.d = 0x{value:06X};")
			self.cycles(MEM_ABSOLUTE_24)
		elif mode == 0x03:
			self.op = self.rdop()
			form = self.op & 0x03
			if form == 0x00:  # (xrr)
				self.emit(f"c->ea2.d = *tl_get_reg32(c, 0x{self.op:02X});")
				self.cycles(MEM_GPR_INDIRECT)
			elif form == 0x01:  # (xrr+d16)
				value = self.rdop()
				value |= self.rdop() << 8
				self.emit(f"c->ea2.d = *tl_get_reg32(c, 0x{self.op:02X}) + {signed16(value)};")
				self.cycles(MEM_GPR_INDEX)
			elif form == 0x03:
				if self.op == 0x03:  # (xrr+r8)
					self.op = self.rdop()
					self.emit(f"c->ea2.d = *tl_get_reg32(c, 0x{self.op:02X});")
					self.op = self.rdop()
					self.emit(f"c->ea2.d += (int8_t)*tl_get_reg8(c, 0x{self.op:02X});")
					self.cycles(MEM_GPR_REG_INDEX)
				elif self.op == 0x07:  # (xrr+r16)
					self.op = self.rdop()
					self.emit(f"c->ea2.d = *tl_get_reg32(c, 0x{self.op:02X});")
					self.op = self.rdop()
					self.emit(f"c->ea2.d += (int16_t)*tl_get_reg16(c, 0x{self.op:02X});")
					self.cycles(MEM_GPR_REG_INDEX)
				elif self.op == 0x13:  # (pc+d16)
					value = self.rdop()
					value |= self.rdop() << 8
					self.emit(f"c->ea2.d = {self.relative(self.pc + signed16(value))};")
					self.cycles(MEM_GPR_INDEX)
		elif mode == 0x04:  # (-xrr)
			self.op = self.rdop()
			step = 1 << (self.op & 0x03)
			self.emit(f"{{ uint32_t *reg = tl_get_reg32(c, 0x{self.op:02X}); *reg -= {step}; c->ea2.d = *reg; }}")
			self.cycles(MEM_INDIRECT_PREPOST)
		elif mode == 0x05:  # (xrr+)
			self.op = self.rdop()
			step = 1 << (self.op & 0x03)
			self.emit(f"{{ uint32_t *reg = tl_get_reg32(c, 0x{self.op:02X}); c->ea2.d = *reg; *reg += {step}; }}")
			self.cycles(MEM_INDIRECT_PREPOST)
		self.op = self.rdop()
		inst = self.tables[table][self.op]
		self.prepare_operands(inst)
		self.call(inst)

	def op_C0(self):
		self.memory("c0")

	def op_D0(self):
		self.memory("d0")

	def op_E0(self):
		self.memory("e0")

	def op_F0(self):
		self.memory("f0")

	def register(self, table, current, other):
		"""oC8, oD8, op_E8: a register, of the current bank (the prefix's low bits) or named by the next byte."""
		if self.op & 0x08:
			for field, accessor, argument in current:
				self.emit(f"c->{field} = tl_{accessor}(c, 0x{argument(self.op):02X});")
		else:
			self.op = self.rdop()
			for field, accessor in other:
				self.emit(f"c->{field} = tl_{accessor}(c, 0x{self.op:02X});")
		self.op = self.rdop()
		inst = self.tables[table][self.op]
		self.prepare_operands(inst)
		self.call(inst)

	def oC8(self):
		same = lambda op: op
		self.register("c8", [("p2_reg8", "get_reg8_current", same),
			("p2_reg16", "get_reg16_current", lambda op: (op >> 1) & 0x03)],
			[("p2_reg8", "get_reg8"), ("p2_reg16", "get_reg16")])

	def oD8(self):
		same = lambda op: op
		self.register("d8", [("p2_reg16", "get_reg16_current", same), ("p2_reg32", "get_reg32_current", same)],
			[("p2_reg16", "get_reg16"), ("p2_reg32", "get_reg32")])

	def op_E8(self):
		self.register("e8", [("p2_reg32", "get_reg32_current", lambda op: op)], [("p2_reg32", "get_reg32")])
